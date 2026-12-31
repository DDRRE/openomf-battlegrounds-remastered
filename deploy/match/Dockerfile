FROM scratch
COPY --chmod=0555 linux/openbg-host /usr/bin/openbg-host
COPY --chown=65532:65532 --chmod=0750 run/ /run/openbg/
ENV HOME=/run/openbg OPENBG_PROFILE_DIR=/run/openbg OPENBG_NO_MUSIC=1
USER 65532:65532
WORKDIR /run/openbg
EXPOSE 2002/udp
STOPSIGNAL SIGTERM
ENTRYPOINT ["/usr/bin/openbg-host"]
CMD ["--data","/game/Data","--bind","0.0.0.0","--port","2002","--max-players","8","--limit","2","--name","Local match","--log-format","json","--status-file","/run/openbg/status.json","--drain-seconds","10"]
