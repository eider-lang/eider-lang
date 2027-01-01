#!/bin/sh
# Other implementations that the libraries' tests talk to, for a fresh Fedora 44 machine, as root (job.sh):
#   sh scripts/release-env/libtools.sh <directory>
# programs go to <directory>/bin, and a Python with protobuf and grpcio-tools to <directory>/py. A test whose program is not there says
# `skip`, and a release's checks take no skip for a pass (scripts/qualify.sh part). Every version is fixed here.
set -e
d=$1; mkdir -p "$d/bin" "$d/pwsh"
fetch() { curl -fsSL --retry 3 --retry-all-errors --connect-timeout 20 --speed-limit 1000 --speed-time 60 -o "$2" "$1" && echo "$3  $2" | sha256sum -c -; }   # url file sha256
# (and Fedora's own packages for them: packages-libraries.txt, which job.sh installs)
fetch https://github.com/summerwind/h2spec/releases/download/v2.6.0/h2spec_linux_amd64.tar.gz "$d/h2spec.tgz" 157ee0de702e01ad40e752dbf074b366027e550c8e7504f9450da2809e279318
tar -xzf "$d/h2spec.tgz" -C "$d/bin" h2spec
fetch https://github.com/PowerShell/PowerShell/releases/download/v7.7.1/powershell-7.7.1-linux-x64.tar.gz "$d/pwsh.tgz" a65a8c81e51dbc4d4f492c737b0a0c635444107748bfb470b04819932dde79eb
tar -xzf "$d/pwsh.tgz" -C "$d/pwsh"; chmod 755 "$d/pwsh/pwsh"; ln -sf ../pwsh/pwsh "$d/bin/pwsh"
GOBIN=$d/bin GOPATH=$d/go GOFLAGS=-modcacherw GOPROXY=https://proxy.golang.org GOSUMDB=sum.golang.org go install github.com/fullstorydev/grpcurl/cmd/grpcurl@v1.9.3
python3 -m venv "$d/py"; "$d/py/bin/pip" -q install --disable-pip-version-check protobuf==7.35.1 grpcio-tools==1.86.1
rm -rf "$d/h2spec.tgz" "$d/pwsh.tgz" "$d/go"
