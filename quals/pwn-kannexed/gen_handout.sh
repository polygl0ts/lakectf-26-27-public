#!/bin/sh

rm -rf handout
mkdir -p handout
cp source/rootfs.cpio handout/.
cp source/bzImage handout/.
cp source/BUILDING.md handout/.
cp deploy/run handout/.
cp source/run.sh.deploy handout/run.sh
cp source/0001-very-secure-patch.patch handout/.

cp ./compose.yaml handout/.
cp ./Dockerfile handout/.

tar cvfz kannexed.tar.gz handout/ 
rm -rf handout/
