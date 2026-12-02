# golden-gate-fat-kext-mount: FAT and exFAT volumes mount with the kernel's msdosfs and exfat kexts, not FSKit.
# 27.2.1's FSKit modules (com.apple.fskit.msdos/.exfat) mount through lifs.kext. This image's lifs is Tahoe's
# (25G325 x86_64; 26B131 ships lifs for arm64e only) and its request and reply layouts differ from 27's
# LiveFS/FSKit (README), so fskitd's mount() never returns and DiskArbitration queues every later mount of the
# disk behind it. diskarbitrationd mounts with the kext a file system whose bundle lists "kext" in
# FSImplementation (msdos.fs and exfat.fs list UserFS and kext) when DAMountMethod is "kext". Other keys are kept.
D="$DATA/Library/Preferences/SystemConfiguration"
F="$D/com.apple.DiskArbitration.diskarbitrationd.plist"
for d in "$DATA/Library/Preferences" "$D"; do
    [ -d "$d" ] || { mkdir -p "$d"; chown root:wheel "$d"; chmod 755 "$d"; }
done
[ -f "$F" ] || plutil -create xml1 "$F"
plutil -replace DAMountMethod -string kext "$F"
chown root:wheel "$F"
chmod 644 "$F"
plutil -lint "$F"
plutil -p "$F"