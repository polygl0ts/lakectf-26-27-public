docker run --rm -v "$PWD":/w -w /w ubuntu:19.04 bash -c '
  sed -i "s|http://archive.ubuntu.com/ubuntu|http://old-releases.ubuntu.com/ubuntu|g; s|http://security.ubuntu.com/ubuntu|http://old-releases.ubuntu.com/ubuntu|g" /etc/apt/sources.list &&
  apt-get update &&
  apt-get install -y gcc-multilib &&
  gcc -m32 -ggdb -static-pie -Wl,-z,relro,-z,now -fstack-protector-all -fomit-frame-pointer chal.c -o chal'
