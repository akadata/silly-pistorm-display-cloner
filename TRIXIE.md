# TRIXIE.md

These notes document the known steps needed on Debian **Trixie** (and similar newer distros) to build and use **Raspberry Pi userland** headers/libs required by projects that include `bcm_host.h` / DispmanX APIs.

The goal is to:

1. Clone `userland`
2. Patch **CMake minimum version** declarations that still reference **2.8**
3. Build the libraries
4. Install headers/libs manually (system-wide)
5. Verify with a small compile test

> Editor: use `vim` for all edits.

---

## 1) Clone Raspberry Pi userland

Choose a working directory and clone:

```sh
cd ~
git clone https://github.com/raspberrypi/userland.git
cd userland
```

---

## 2) Update old CMake minimum versions (2.8 → 3.31.6)

On Trixie, older CMake declarations can cause configuration errors. Any file complaining about a minimum version of `2.8` should be updated.

### Strategy

1. Run CMake to provoke the error.
2. Use `grep`/`find` to locate files that declare `2.8`.
3. Edit each file and replace:

* `cmake_minimum_required(VERSION 2.8)`

with:

* `cmake_minimum_required(VERSION 3.31.6)`

### Find candidate files

From the `userland` repo root:

```sh
# fast scan for common minimum-version declarations
grep -RIn "cmake_minimum_required" .

# specifically locate any 2.8 declarations
grep -RIn "cmake_minimum_required\s*(\s*VERSION\s*2\.8" .
```

If CMake complains about some other file (not necessarily caught by the exact grep), search the file path mentioned in the error and update it.

### Edit each match

Open each reported file with vim and change the minimum version:

```sh
vim path/to/CMakeLists.txt
```

Inside vim, replace `2.8` with `3.31.6` where it is used as the minimum:

* change the exact `cmake_minimum_required(...)` line(s)

Save and exit.

Repeat until no CMake minimum version errors remain.

---

## 3) Build userland

Create a clean build directory and configure:

```sh
cd ~/userland
rm -rf build
mkdir -p build
cd build

cmake ..
```

Then build:

```sh
make -j"$(nproc)"
```

If the full build fails in components not needed by your project (e.g., legacy Khronos/ARMv6 assembly), it can still be useful to ensure **at least** the following are built successfully:

* `libbcm_host.so`
* `libvcos.so`
* `libvchiq_arm.so`

You can try building those targets specifically:

```sh
make -j"$(nproc)" bcm_host
```

---

## 4) Install headers manually (system-wide)

Trixie may not provide the historical dev packages that used to ship these headers. Installing the headers and includes manually makes builds work again.

From the `userland` repo root:

```sh
cd ~/userland

sudo install -d /usr/local/include

# This copies the generated include tree produced by the build.
# It contains interface/* and vcinclude/*.
sudo cp -a build/inc/interface /usr/local/include/
sudo cp -a build/inc/vcinclude  /usr/local/include/

# This is the public header many projects include directly.
sudo cp -a host_applications/linux/libs/bcm_host/include/bcm_host.h /usr/local/include/
```

If your project expects additional userland headers not covered above, locate them in the repo and copy them into `/usr/local/include` while preserving their relative paths.

---

## 5) Install libraries manually (system-wide)

Copy the built shared libraries into `/usr/local/lib` and refresh the dynamic linker cache:

```sh
sudo install -d /usr/local/lib

sudo cp -a build/lib/libbcm_host.so*  /usr/local/lib/
sudo cp -a build/lib/libvcos.so*      /usr/local/lib/
sudo cp -a build/lib/libvchiq_arm.so* /usr/local/lib/

sudo ldconfig
```

---

## 6) Verify with a minimal compile test

Create a quick test program:

```sh
cat > /tmp/test_bcm.c <<'EOF'
#include <bcm_host.h>
int main(){ bcm_host_init(); return 0; }
EOF
```

Compile and link:

```sh
cc /tmp/test_bcm.c -o /tmp/test_bcm \
  -I/usr/local/include \
  -L/usr/local/lib \
  -lbcm_host -lvchiq_arm -lvcos -lpthread -ldl
```

Run it:

```sh
/tmp/test_bcm ; echo $?
```

Expected output: `0`

---

## Notes

* This approach intentionally avoids relying on Trixie packages that may not exist.
* This installs to `/usr/local` so it does not overwrite distro-managed files.
* If another project needs these, it should now compile with `-I/usr/local/include` and `-L/usr/local/lib` (or rely on the system default include/lib search paths if configured).

