# CreeperOS

(janky) x86_64 kernel and stuff  (now with an half as janky igpu driver).

## Clone
```sh
git clone --recursive < url > # don't be stupid like me and forget submodules
```
## Build
```sh
make            # builds iso
```

## Run
```sh
make run            # builds iso and runs qemu
make run-gdb            # starts qemu with gdb port
make gdb            # start gdb (not qemu)
```
(remove -enable-kvm if no kvm in top GNUmakefile)
## Clean
```
make clean
```