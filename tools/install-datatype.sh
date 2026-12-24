#!/bin/sh
# Copy a class built by build-datatype.sh into an AROS system directory.
# usage: tools/install-datatype.sh PROFILE DEST
set -eu
cd "$(dirname "$0")/.."
profile=$1 dest=$2
[ -n "$dest" ] || { echo "usage: make install PROFILE=$profile DEST=/path/to/AROS   (the directory that is SYS:)" >&2; exit 2; }
set -- build/datatype/*-"$profile"
[ -d "$1" ] || { echo "Not built yet: make datatype PROFILE=$profile" >&2; exit 1; }
for d in Classes/DataTypes Devs/DataTypes; do
	[ -d "$dest/$d" ] || { echo "$dest/$d is missing; is $dest the system directory of an AROS?" >&2; exit 1; }
done
cp "$1/Classes/DataTypes/markdown.datatype" "$dest/Classes/DataTypes/"
cp "$1/Devs/DataTypes/Markdown" "$dest/Devs/DataTypes/"
echo "Installed in $dest. In a running AROS: AddDataTypes REFRESH"
