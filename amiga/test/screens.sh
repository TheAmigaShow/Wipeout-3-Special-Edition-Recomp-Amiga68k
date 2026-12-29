r() { n=$1; shift; echo "== $n"; qemu-m68k ./rig "$@" 2>&1; }
r low-exact      1 2 0 320 256 n320.raw o1.ppm 320x240 320x256 512x256 640x480
r low-240        1 2 0 320 256 n320.raw o2.ppm 320x240 640x480 800x600
r low-640x480    1 2 0 320 256 n320.raw o3.ppm 640x480 800x600
r low-640x512    0 2 0 320 256 n320.raw o4.ppm 640x480 640x512
r wide-exact     1 1 0 512 256 n512.raw o5.ppm 320x256 512x256 512x384 640x480
r wide-384       0 1 0 512 256 n512.raw o6.ppm 512x384 640x480
r tall           1 1 1 512 256 n512.raw o7.ppm 512x256 512x384 640x480
r wide-640       1 1 0 512 256 n512.raw o8.ppm 640x480
r normal         1 0 0 512 256 n512.raw o9.ppm 320x256 640x480
r low-title      1 2 0 640 224 t640.raw o10.ppm 320x256 640x480
r low-movie      1 2 0 320 240 small.raw o11.ppm 320x256 640x480
r wide-movie     1 1 0 320 240 small.raw o12.ppm 512x256 640x480
r nothing        1 2 0 320 256 n320.raw o13.ppm 320x200
