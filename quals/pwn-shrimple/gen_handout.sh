#!/bin/sh

rm -rf handout
mkdir -p handout
cp source/rootfs.cpio handout/.
cp source/bzImage handout/.
cp source/BUILDING.md handout/.
cp source/shrimpler.ko handout/.
cp source/Makefile handout/.
cp source/kconfig handout/.
cp source/shrimpler.c handout/.
cp source/run.sh.deploy handout/run.sh

cp deploy/run handout/.
cp deploy/entrypoint.py handout/.
cp deploy/init handout/.

echo "EPFL{yayayaya}" > handout/flag.txt

cp ./compose.yaml handout/.
cp ./Dockerfile handout/.

tar cvfz shrimple.tar.gz handout/ 
rm -rf handout/
