#!/bin/bash
# make_deb.sh VERSION : on an x86 Debian build host, in the directory with the sources. Nothing of the stock firmware goes in.
set -euo pipefail; V=${1:?version}; H=$(cd "$(dirname "$0")" && pwd); cd "$H"; D=$(mktemp -d); trap 'rm -rf "${D:?}"' EXIT
L=$D/usr/lib/pomera-stock; mkdir -p "$L" "$D/usr/bin" "$D/usr/sbin" "$D/usr/share/doc/pomera-stock" "$D/DEBIAN"
arm-linux-gnueabihf-gcc -O2 -Wall -Wno-misleading-indentation -Wno-format-truncation -D_FORTIFY_SOURCE=2 -fstack-protector-strong -fPIE -pie -Wl,-z,relro,-z,now -idirafter /usr/include -o "$D/usr/bin/pomera" pomera.c
arm-linux-gnueabihf-gcc -shared -fPIC -O2 -marm -march=armv7-a -mfloat-abi=soft -nostdlib -fno-stack-protector -fno-builtin -Wl,--unresolved-symbols=ignore-all -o "$L/shim.so" shim.c
arm-linux-gnueabihf-strip "$D/usr/bin/pomera" "$L/shim.so"; install -m 644 memo_import.py "$L/"; install -m 755 pomera-stock-setup "$D/usr/sbin/"
X=$D/usr/share/doc/pomera-stock; [ -d public ] && P=public || P=.          # the public tree has these files at its top
{ printf 'pomera-stock\nhttps://github.com/yasoteien/pomera-stock\n\nThis package holds no part of the stock firmware: the setup command reads it from\nthe machine it runs on. The licence below is for the programs of this package only.\n\n'; cat $P/LICENSE; } > "$X/copyright"
gzip -9n < $P/CHANGELOG.md > "$X/changelog.gz"; install -m 644 $P/README.md $P/README.en.md "$X/"
mkdir -p "$D/usr/share/lintian/overrides"; printf 'pomera-stock: elevated-privileges 4750 root/video [usr/bin/pomera]\n' > "$D/usr/share/lintian/overrides/pomera-stock"
cat > "$D/DEBIAN/control" <<C
Package: pomera-stock
Version: $V
Architecture: armhf
Maintainer: yasoteien <263659156+yasoteien@users.noreply.github.com>
Depends: libc6, python3, util-linux, mount
Section: editors
Homepage: https://github.com/yasoteien/pomera-stock
Priority: optional
Description: ポメラ DM250 の純正エディタを Debian のコンソールで開く
 本体の内蔵メモリにある純正エディタと ATOK を取り出し、pomera コマンドで開けるようにします。
 純正のファイルは含みません。最初に 1 回だけ sudo pomera-stock-setup を実行してください。
C
cat > "$D/DEBIAN/postinst" <<'C'
#!/bin/sh
set -e
if [ "$1" = configure ]; then
	# setuid root, but only for the people who may use the screen anyway
	dpkg-statoverride --list /usr/bin/pomera >/dev/null 2>&1 || { chown root:video /usr/bin/pomera; chmod 4750 /usr/bin/pomera; }
	/usr/sbin/pomera-stock-setup --check || echo "pomera-stock: 最初に 1 回だけ、sudo pomera-stock-setup を実行してください"
fi
C
cat > "$D/DEBIAN/postrm" <<'C'
#!/bin/sh
set -e
if [ "$1" = purge ]; then rm -rf --one-file-system /var/lib/pomera-stock; fi
C
chmod 755 "$D" "$D/DEBIAN/postinst" "$D/DEBIAN/postrm"; chmod -R go-w "$D"; O=pomera-stock_${V}_armhf.deb; fakeroot dpkg-deb --build -Zxz "$D" "$O" >/dev/null; dpkg-deb -c "$O" | awk '{print $1,$3,$6}'; ls -la "$O"
