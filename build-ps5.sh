#!/bin/bash
# Build the PS5 home screen app into dist/PPSA96666. Set PS5_PAYLOAD_SDK first; see README.md.
set -eo pipefail; cd "$(dirname "$0")"
S="${PS5_PAYLOAD_SDK:?set PS5_PAYLOAD_SDK to the unpacked ps5-payload-sdk folder}"
L="${LLVM_BIN:-/opt/homebrew/opt/llvm@18/bin}"; export BLOOD_LLVM_BIN="$L"
V=ps5/vendor; A=dist/PPSA96666; mkdir -p build $A/sce_sys $A/sce_module

# Blood to an x86-64 library, with its Linux libc calls renamed to the ones in ps5/compat.c
(cd core && BLOOD_CPU=znver2 BLOOD_CC="$PWD/../tools/ps5-cc" blood build tank --emit staticlib --target x86_64-unknown-linux-musl --emit-header ../build/tank.h -o ../build/libtank-ps5.a | cat)
"$L/llvm-objcopy" --redefine-syms=ps5/renames.txt build/libtank-ps5.a

VER=$(blood --version | awk '{print $2}'); [ -n "$VER" ]
for f in start compat main; do
  "$L/clang" --target=x86_64-sie-ps5 -march=znver2 -O2 -Wall -femulated-tls -fno-plt -fno-stack-protector -fPIC --sysroot="$S" -isystem "$S/target/include" \
    -Ibuild -Ihost -DBLOOD_VERSION="\"$VER\"" -c ps5/$f.c -o build/$f.o
done
# libkernel before libc: its mmap and mprotect win over the SDK's raw system calls, which apps can't make
"$L/ld.lld" -m elf_x86_64 -pie -T $V/ps5-elf.ld -e _start --version-script=$V/ps5-app-symbols.map --eh-frame-hdr -z max-page-size=0x4000 --hash-style=gnu --gc-sections \
  -L "$S/target/lib" -o build/app.elf build/start.o build/main.o build/compat.o build/libtank-ps5.a \
  -lkernel -lSceLibcInternal -lc -lSceVideoOut -lSceAudioOut -lScePad -lSceUserService -lSceSystemService

# Convert and self-sign (only a jailbroken console accepts the result)
[ -x build/tool ] || clang++ -std=c++20 -O1 $V/tool/*.cpp -lz -o build/tool
[ -x build/libc-builder ] || clang++ -std=c++20 -O1 $V/libc-prx/libc_builder.cpp -lz -o build/libc-builder
build/tool link --in build/app.elf --out build/eboot.elf --stub-dir "$S/target/lib" --module-sdk 0x02000009 --file-name eboot.elf >/dev/null
build/tool self --sign --in build/eboot.elf --out $A/eboot.bin >/dev/null
build/libc-builder $V/libc-prx/api-surface.txt $V/libc-prx/imports.txt build/libc.elf >/dev/null
build/tool self --sign --in build/libc.elf --out $A/sce_module/libc.prx >/dev/null
cp ps5/param.json ps5/icon0.png $A/sce_sys/
echo "built $A with Blood $VER"
