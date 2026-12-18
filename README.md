# SCREW OS – build the ISO yourself

This README is everything you need to build the SCREW OS live/installer ISO from source on your own computer, check it,
boot it in QEMU (BIOS and UEFI) and write it to a USB stick.

* Source used for the reference ISO: git tag **`iso-20261208`** (commit `a7eeb1a`). Later commits only add this README and
  moved the old status file (see "What is inside").
* Output name: `build/iso/screwos-20261208-amd64.iso` (the date comes from `SOURCE_DATE_EPOCH`, see step 4).
* **KryOffice is NOT included in this ISO.** It is a separate, very long ONLYOFFICE build that has never been completed
  (see `kryoffice/BUILD_STATUS.md`). The build prints `KRYOFFICE_DEB not set: this ISO will NOT contain KryOffice`.
  Nothing is missing by accident: the Office icons/launchers are simply not there.

## 0. What to expect (honest limits)

| Item | Fact |
|---|---|
| Same source, same recipe | Yes – this tree is exactly what built the reference ISO. |
| **Byte-identical ISO** | **No.** The build downloads Ubuntu 24.04 packages from `archive.ubuntu.com`; their versions change over time and file timestamps differ. Your ISO will have **a different SHA-256** from mine, and a slightly different size. That is normal. Verify *your own* file with the checksum the build writes (step 6). |
| Reference ISO I built | `screwos-20261208-amd64.iso`, 753,770,496 bytes, SHA-256 `d4d32ee561e94b3dad459450e4c4da783dd91d2820a93ec287d22ab1b2538dad` (for comparison only). |
| Time / disk / network | About 25 minutes on 2 cores, ~10 GB free disk, ~1.5 GB download, internet access to `archive.ubuntu.com`. |
| Needs | **Ubuntu 24.04 (noble), x86_64, root.** A real Ubuntu install or an Ubuntu 24.04 virtual machine is recommended. WSL2 is **untested** by me and may fail at `debootstrap`/`mount`; do not use it unless you accept that. |
| Never touches your disks | The build only writes inside the source folder (`build/`) and installs build packages with `apt`. It does not partition or write any block device. |

## 1. Get the source

Use the `screw-os-source` archive you were given (`tar -xzf screw-os-source-iso-20261208.tar.gz`), or the git bundle:

```bash
git clone screw-os-iso-20261208.bundle screw-os && cd screw-os && git checkout iso-20261208
```

Keep the folder path free of spaces.

## 2. Install dependencies (Ubuntu 24.04)

```bash
sudo apt-get update
sudo apt-get install -y --no-install-recommends \
  debootstrap squashfs-tools xorriso grub-pc-bin grub-efi-amd64-bin grub-common mtools dosfstools \
  cmake ninja-build g++ pkg-config qt6-base-dev qt6-wayland-dev libqt6svg6-dev \
  libpolkit-gobject-1-dev libsystemd-dev ca-certificates
```

(`build-iso.sh` runs the same `apt-get install` in its first stage, but without `apt-get update`, so run the commands above first.)
For the optional tests in steps 7–8 also install: `sudo apt-get install -y qemu-system-x86 ovmf`.

## 3. Check your machine

```bash
lsb_release -ds            # Ubuntu 24.04.x LTS
uname -m                   # x86_64
df -h .                    # at least 10 GB free
curl -sI http://archive.ubuntu.com/ubuntu/dists/noble/Release | head -1   # HTTP/1.1 200 OK
```

## 4. Build

```bash
cd screw-os
sudo SOURCE_DATE_EPOCH=$(date -u -d 2026-12-08 +%s) bash scripts/build-iso.sh 2>&1 | tee build.log
```

The stages are: `tools bootstrap packages compile install kryoffice configure prune squashfs iso checksum`.
Setting `SOURCE_DATE_EPOCH` only fixes the **date in the file name** to `20261208`; without it the file is named with today's date.
If a stage fails you can re-run only later stages, e.g. `sudo STAGES="install configure prune squashfs iso checksum" bash scripts/build-iso.sh`
(each stage needs the earlier ones to have completed once). To start over: `sudo rm -rf build/iso-work build/iso-release`.

Result:

```
build/iso/screwos-20261208-amd64.iso
build/iso/SHA256SUMS
```

## 5. What the ISO contains

Ubuntu 24.04 base (debootstrap, systemd), labwc (Wayland), the SCREW desktop shell (taskbar, Start, Settings, Explorer,
Task Manager, Notepad, Calculator, Paint, Terminal, SCREW AI front end), Control Center, `screw-install`, and
**SCREW OS HELLO** (first-boot setup, `docs/SCREW_HELLO.md`). Boot menu: live, live with safe graphics, installer shell,
recovery shell. KryOffice: **not included**.

## 6. Verify the checksum

The build already ran `sha256sum -c`. Do it again by hand, and keep the number to compare after copying or downloading the file elsewhere:

```bash
cd build/iso
sha256sum -c SHA256SUMS            # screwos-20261208-amd64.iso: OK
sha256sum screwos-20261208-amd64.iso
```

Your hash will differ from the reference hash in section 0 (see "Byte-identical ISO"). If you copy the ISO to another computer, compare the
`sha256sum` on both sides – those two must match exactly. Windows: `certutil -hashfile screwos-20261208-amd64.iso SHA256`.

## 7. Test boot in QEMU – BIOS (legacy)

```bash
qemu-system-x86_64 -m 2048 -smp 2 -cdrom build/iso/screwos-20261208-amd64.iso -boot d \
  -vga std -nic user,model=virtio-net-pci -device qemu-xhci -device usb-kbd -device usb-tablet \
  $( [ -r /dev/kvm ] && echo "-enable-kvm -cpu host" || echo "-cpu max" )
```

Choose "SCREW OS (live)". Without KVM it is slow: allow 3–5 minutes to reach the desktop (taskbar on a blue background).

## 8. Test boot in QEMU – UEFI

```bash
cp /usr/share/OVMF/OVMF_VARS_4M.fd /tmp/screw-vars.fd
qemu-system-x86_64 -m 2048 -smp 2 -cdrom build/iso/screwos-20261208-amd64.iso -boot d \
  -drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd \
  -drive if=pflash,format=raw,file=/tmp/screw-vars.fd \
  -vga std -nic user,model=virtio-net-pci -device qemu-xhci -device usb-kbd -device usb-tablet \
  $( [ -r /dev/kvm ] && echo "-enable-kvm -cpu host" || echo "-cpu max" )
```

Inside the live system, open a terminal and run `ls /sys/firmware/efi` – it exists only in a UEFI boot.
Mouse note: in my earlier QEMU tests clicks sometimes did not register while the keyboard (Ctrl+Esc opens Start) did; try `-device usb-tablet` as above or the keyboard.

### Test the first-boot setup (SCREW OS HELLO) in a VM only

Never do this on your real disk. Make a scratch disk and install into it from the live system:

```bash
qemu-img create -f qcow2 /tmp/screw-test.qcow2 12G
# add:  -drive file=/tmp/screw-test.qcow2,if=virtio,format=qcow2   to the QEMU command above
# in the live system (boot entry "Install SCREW OS ..." or a terminal):  lsblk ; sudo screw-install --help
sudo screw-install --disk /dev/vda --hello      # asks for confirmation; /dev/vda is the VIRTUAL disk – check with lsblk first
```

After reboot (boot the disk only: same command without `-cdrom ... -boot d`) the setup assistant should appear instead of a login prompt.

## 9. Write the ISO to a USB stick safely

The ISO is a hybrid image (BIOS + UEFI). Writing it **erases the whole USB stick**. Use a stick you can lose.

**Easiest (Windows or Linux): balenaEtcher or Rufus.** Select the ISO, select the USB stick (check its size!), flash. In Rufus choose
**"DD Image mode"** if it asks. Do not select an internal disk.

**Linux command line:**

```bash
lsblk -o NAME,SIZE,MODEL,TRAN,MOUNTPOINTS      # unplug/replug the stick and find it, e.g. /dev/sdb (TRAN = usb)
sudo umount /dev/sdb* 2>/dev/null
sudo dd if=build/iso/screwos-20261208-amd64.iso of=/dev/sdX bs=4M status=progress conv=fsync   # replace sdX!
sync
```

Rules: use the whole device (`/dev/sdb`, not `/dev/sdb1`); if the device has your system or data (check `lsblk`), stop;
the wrong `of=` destroys that disk. Boot from it via your computer's boot menu (F12/F10/Esc/Del), choose UEFI or Legacy.
Secure Boot: the image is **not signed** – turn Secure Boot off to boot it. Booting the live system does not change your internal disks.
The installer (`screw-install`) does erase the target disk you give it; it never picks a disk by itself and (unless you pass `--yes`) makes you type the device name to confirm.
**Do not point it at a disk that holds Windows or data you need.**

## 10. What was actually tested (and what was not)

Tested by me:
* `scripts/build-iso.sh` ran to completion on Ubuntu 24.04.5 (cloud sandbox, root, 2 cores) twice from this source line, producing `screwos-20261208-amd64.iso` (reference ISO) and passing its own `sha256sum -c`.
* **Clean-room check:** I exported tag `iso-20261208` with `git archive` into an empty folder and ran `SOURCE_DATE_EPOCH=… scripts/build-iso.sh` there (so nothing outside the archive was used). It produced `build/iso/screwos-20261208-amd64.iso` (768,387,072 bytes, SHA-256 `2bba6b19c06eae73a5810e653e8ed6f902a3d7ac4631f1fb2a07d2ea985c8a82`) and passed `sha256sum -c`. The size and hash differ from the reference ISO, which confirms the build is **not** byte-reproducible (see section 0). That run was interrupted once inside the `squashfs` stage when my session paused; I re-ran `STAGES="squashfs iso checksum"` in the same folder to finish it.
* The clean-room ISO booted in QEMU **UEFI** (OVMF, no KVM) with automatic login of the live user and reached the desktop (taskbar on blue background).
* The reference ISO booted in QEMU **BIOS** (no KVM) to the live desktop (taskbar visible).
* Earlier ISO (2026-12-03, before HELLO) passed BIOS and UEFI live boots and a disk install/reboot in QEMU (`tests/iso/TEST_RESULTS.md`).
* HELLO helper and wizard tests with a scratch root (`ctest`, needs root), and the real desktop screenshot audit (`screwos/screenshots/REPORT.md`).

**Not tested:** BIOS boot of the clean-room ISO (the reference ISO was tested in BIOS); installing with `screw-install --hello` and the first-boot assistant in a real boot; polkit rule for HELLO in a real session;
real Wi-Fi; real hardware; USB writing; WSL2; building on anything other than Ubuntu 24.04.

## 11. Troubleshooting

| Symptom | Fix |
|---|---|
| `run as root` | Use `sudo`. |
| `debootstrap` cannot reach the mirror | Check step 3; set `MIRROR=http://<local mirror>/ubuntu` if needed. |
| `E: Unable to locate package qt6-base-dev` | Enable `universe`: `sudo add-apt-repository universe && sudo apt-get update`. |
| Out of disk | Need ~10 GB; `sudo rm -rf build/iso-work build/iso-release` and retry. |
| Mounts left behind after an interrupted build | `sudo umount build/iso-work/rootfs/{dev,proc,sys} 2>/dev/null` then rerun. |
| Black screen in the VM | Wait (software rendering is slow), or pick "live, safe graphics" in the boot menu. |

Other documentation: `docs/` (e.g. `SCREW_HELLO.md`, `SCREW_SETTINGS.md`, `KRYOFFICE.md`); the previous development status page is `docs/DEVELOPMENT_STATUS.md`.
