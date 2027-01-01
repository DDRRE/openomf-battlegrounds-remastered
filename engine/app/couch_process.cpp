#include "couch_process.h"
#include <stdexcept>
#include <system_error>
#include <chrono>
#include <thread>
#include <utility>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <spawn.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

namespace couch {
namespace fs=std::filesystem;
#ifdef _WIN32
namespace {
struct Handle {
	HANDLE h;
	~Handle(){ if(h && h!=INVALID_HANDLE_VALUE) CloseHandle(h); }
};
std::wstring wide(const std::string &text) {
	if (text.empty()) return {};
	int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.c_str(),-1,nullptr,0);
	if (!n) throw std::runtime_error("invalid UTF-8 argument");
	std::wstring result(n,0);
	MultiByteToWideChar(CP_UTF8,0,text.c_str(),-1,result.data(),n);
	result.pop_back();
	return result;
}
std::wstring quoted_arg(const std::wstring &arg) {
	std::wstring out=L"\"";
	size_t slashes=0;
	for (auto c:arg) {
		if (c==L'\\') { ++slashes; continue; }
		if (c==L'"') out.append(slashes+1,L'\\');
		out.append(slashes,L'\\'); slashes=0; out+=c;
	}
	out.append(2*slashes,L'\\'); out+=L'"';
	return out;
}
struct IgnoreCase {
	bool operator()(const std::wstring &a,const std::wstring &b) const {
		return CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_LESS_THAN;
	}
};
std::vector<wchar_t> environment(const Child::Env &vars) {
	std::map<std::wstring,std::wstring,IgnoreCase> all;
	auto *env=GetEnvironmentStringsW();
	if (!env) throw std::runtime_error("cannot obtain child environment");
	for (auto *p=env; *p; p+=wcslen(p)+1) {
		const auto *mid=wcschr(p+1,L'=');
		if (!mid) continue;
		std::wstring k(p,size_t(mid-p));
		if (_wcsnicmp(k.c_str(),L"OPENBG_",7) && k!=L"HOLD" && k!=L"MOUSE" && k!=L"SHOTS")
			all[k]=mid+1;
	}
	FreeEnvironmentStringsW(env);
	for (auto &[k,v]:vars) if (!v.empty()) all[wide(k)]=wide(v);
	std::vector<wchar_t> block;
	for (auto &[k,v]:all) {
		std::wstring line=k+L"="+v;
		block.insert(block.end(),line.begin(),line.end()); block.push_back(0);
	}
	block.push_back(0);
	return block;
}
struct AttributeList {
	std::vector<unsigned char> mem;
	LPPROC_THREAD_ATTRIBUTE_LIST ptr=nullptr;
	AttributeList() {
		SIZE_T n=0; InitializeProcThreadAttributeList(nullptr,1,0,&n);
		mem.resize(n); ptr=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(mem.data());
		if (!InitializeProcThreadAttributeList(ptr,1,0,&n)) throw std::runtime_error("cannot prepare process attributes");
	}
	~AttributeList(){ DeleteProcThreadAttributeList(ptr); }
};
} // namespace
#endif

void Child::launch(const fs::path &directory,const char *program,std::vector<std::string> args,
                   const Env &variables,const fs::path &log,const Mapping *seat) {
	if (alive()) throw std::runtime_error("player already running");
	clean_=false;
	fs::create_directories(log.parent_path());
#ifdef _WIN32
	const auto exe=directory/(std::string(program)+".exe");
	SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES),nullptr,TRUE};
	Handle out{CreateFileW(log.c_str(),GENERIC_WRITE,FILE_SHARE_READ,&sa,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr)};
	Handle in{CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr)};
	if (out.h==INVALID_HANDLE_VALUE || in.h==INVALID_HANDLE_VALUE) throw std::runtime_error("cannot open local log");
	std::vector<HANDLE> inherit{out.h,in.h};
	if (seat) {
		inherit.push_back(reinterpret_cast<HANDLE>(seat->handle()));
		args.insert(args.end(),{"--local-seat",std::to_string(seat->handle())});
	}
	std::wstring command=quoted_arg(exe.wstring());
	for (auto &arg:args) command+=L" "+quoted_arg(wide(arg));
	auto env=environment(variables);
	AttributeList list;
	if (!UpdateProcThreadAttribute(list.ptr,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,inherit.data(),
	                               inherit.size()*sizeof(HANDLE),nullptr,nullptr))
		throw std::runtime_error("cannot limit seat inheritance");
	STARTUPINFOEXW si{};
	si.StartupInfo.cb=sizeof(si); si.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
	si.StartupInfo.hStdInput=in.h; si.StartupInfo.hStdOutput=out.h; si.StartupInfo.hStdError=out.h;
	si.lpAttributeList=list.ptr;
	PROCESS_INFORMATION pi{};
	if (!CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,TRUE,
	                    CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT|CREATE_UNICODE_ENVIRONMENT|CREATE_SUSPENDED,
	                    env.data(),log.parent_path().c_str(),&si.StartupInfo,&pi))
		throw std::system_error(int(GetLastError()),std::system_category(),"cannot start "+exe.filename().string());
	Handle thread{pi.hThread};
	process=reinterpret_cast<intptr_t>(pi.hProcess);
	auto group=CreateJobObjectW(nullptr,nullptr);
	if (group) {
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
		info.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		if (SetInformationJobObject(group,JobObjectExtendedLimitInformation,&info,sizeof(info)) &&
		    AssignProcessToJobObject(group,pi.hProcess)) job=reinterpret_cast<intptr_t>(group);
		else CloseHandle(group);
	}
	if (ResumeThread(thread.h)==DWORD(-1)) { stop(); throw std::runtime_error("cannot start child thread"); }
#else
	const auto exe=(directory/program).string();
	std::vector<std::string> env;
	for (char **p=environ;*p;++p) {
		std::string item=*p; auto key=item.substr(0,item.find('='));
		if (!key.starts_with("OPENBG_") && key!="HOLD" && key!="MOUSE" && key!="SHOTS" && !variables.count(key)) env.push_back(item);
	}
	for (auto &[k,v]:variables) if(!v.empty()) env.push_back(k+"="+v);
	args.insert(args.begin(),exe);
	if (seat) args.insert(args.end(),{"--local-seat","19"});
	auto ptrs=[](auto &list) {
		std::vector<char *> ptr;
		for (auto &s:list) ptr.push_back(s.data());
		ptr.push_back(nullptr); return ptr;
	};
	auto av=ptrs(args), ep=ptrs(env);
	posix_spawn_file_actions_t act;
	int rc=posix_spawn_file_actions_init(&act);
	if (rc) throw std::system_error(rc,std::generic_category(),"cannot start local child");
	rc=posix_spawn_file_actions_addopen(&act,0,"/dev/null",O_RDONLY,0);
	if (!rc) rc=posix_spawn_file_actions_addopen(&act,1,log.c_str(),O_WRONLY|O_CREAT|O_TRUNC,0600);
	if (!rc) rc=posix_spawn_file_actions_adddup2(&act,1,2);
	if (seat && !rc) rc=posix_spawn_file_actions_adddup2(&act,int(seat->handle()),19);
	pid_t pid=0;
	if (!rc) rc=posix_spawn(&pid,exe.c_str(),&act,nullptr,av.data(),ep.data());
	posix_spawn_file_actions_destroy(&act);
	if (rc) throw std::system_error(rc,std::generic_category(),"cannot start "+exe);
	process=pid;
#endif
}
bool Child::alive() {
	if (process==-1) return false;
#ifdef _WIN32
	auto p=reinterpret_cast<HANDLE>(process);
	auto result=WaitForSingleObject(p,0);
	if (result==WAIT_TIMEOUT) return true;
	DWORD status=1;
	clean_=result==WAIT_OBJECT_0 && GetExitCodeProcess(p,&status) && status==0;
	CloseHandle(p);
	if (job!=-1) CloseHandle(reinterpret_cast<HANDLE>(job));
	job=-1;
#else
	int status=0;
	auto r=waitpid(pid_t(process),&status,WNOHANG);
	if (!r || (r<0 && errno==EINTR)) return true;
	clean_=r==pid_t(process) && WIFEXITED(status) && WEXITSTATUS(status)==0;
#endif
	process=-1;
	return false;
}
void Child::stop() {
	if (!alive()) return;
#ifdef _WIN32
	auto p=reinterpret_cast<HANDLE>(process);
	if (WaitForSingleObject(p,1800)==WAIT_TIMEOUT) {
		// Only the child created above. The normal exit uses the seat
		// quit signal and the dedicated server's empty-room shutdown.
		TerminateProcess(p,1);
		WaitForSingleObject(p,1800);
	}
#else
	kill(pid_t(process),SIGTERM);
	for (int i=0;i<90 && alive();++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
	if (alive()) { kill(pid_t(process),SIGKILL); int status=0; waitpid(pid_t(process),&status,0); process=-1; }
#endif
	alive();
}
Child::~Child(){ stop(); }
} // namespace couch
