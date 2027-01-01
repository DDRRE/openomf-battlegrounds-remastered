#pragma once
#include "couch_ipc.h"
#include <filesystem>
#include <map>
#include <vector>

namespace couch {
struct Child {
	using Env=std::map<std::string,std::string>;
	Child()=default;
	Child(const Child &)=delete;
	Child &operator=(const Child &)=delete;
	~Child();
	void launch(const std::filesystem::path &directory,const char *program,std::vector<std::string> args,
	            const Env &variables,const std::filesystem::path &log,const Mapping *seat=nullptr);
	bool alive();
	bool exited_ok() const { return clean_; }
	void stop();
private:
	bool clean_=false;
	intptr_t process=-1;
	intptr_t job=-1;
};
} // namespace couch
