"""macOS27Tool copy-esp: copy the USB stick's OpenCore EFI onto the internal disk's EFI partition, then start from it.

An install from the stick leaves the internal EFI partition empty (install --esp-empty) and the Mac keeps starting the
stick's OpenCore, so its fixes can be made on the stick first. Once they are done, this copies the stick's EFI
partition, file for file, onto the internal one:

1. both EFI partitions are named and checked: the source holds EFI/OC/OpenCore.efi and config.plist, the target is
   the EFI partition (s1, GPT type EFI) of an internal, non-removable disk, and the two are not the same disk
2. whatever the target holds is moved aside to EFI-before-copy-DATE on it (never removed); copying needs the space,
   so when it does not fit next to the copy, the target must be empty first (an install --esp-empty leaves it so)
3. ditto --norsrc --noextattr --noacl (FAT has none of them) from the source's EFI folder to the target's
4. the sha256 of every file is compared, source against target; any difference stops before the start-up disk
5. bless --mount TARGET --setBoot --file TARGET/EFI/OC/OpenCore.efi, unless --no-bless

--dry-run shows the plan and writes nothing. Both partitions are mounted where they are not, and unmounted again.
"""
import hashlib
import os
import plistlib
import time
from pathlib import Path

OPENCORE = Path('EFI/OC/OpenCore.efi')
CONFIG = Path('EFI/OC/config.plist')
EFI_TYPE = 'C12A7328-F81F-11D2-BA4B-00A0C93EC93B'
DITTO = ('ditto', '--norsrc', '--noextattr', '--noacl')


class Refused(Exception):
    pass


def _info(host, device):
    r = host.run(['diskutil', 'info', '-plist', device], check=False)
    try:
        return plistlib.loads(r.stdout)
    except Exception:
        raise Refused('%s: diskutil info failed' % device)


def _partition(host, device, role):
    """(device, info) of an EFI partition: /dev/diskN or diskN names partition 1 of that disk."""
    name = device[5:] if device.startswith('/dev/') else device
    if 's' not in name[4:]:
        name += 's1'
    info = _info(host, name)
    content = (info.get('Content') or '').upper()
    if info.get('WholeDisk') or not (content == 'EFI' or content == EFI_TYPE):
        raise Refused('%s (%s) is not an EFI partition: %s' % (name, role, info.get('Content') or 'unknown type'))
    return name, info


def _mount(host, device, info, writable):
    """The mount point of DEVICE (mounting it, read-only unless WRITABLE): (path, mounted_here)."""
    point = info.get('MountPoint')
    if point:
        if writable and not info.get('WritableVolume', True):
            raise Refused('%s is mounted read-only at %s; unmount it first' % (device, point))
        return Path(point), False
    host.run(['diskutil', 'mount'] + ([] if writable else ['readOnly']) + [device], check=False)
    point = _info(host, device).get('MountPoint')
    if not point:
        raise Refused('%s did not mount' % device)
    return Path(point), True


def files(root):
    """{relative path: sha256} of every file under ROOT/EFI (FAT: no links, no special files)."""
    out = {}
    base = root / 'EFI'
    for d, _, names in os.walk(base):
        for n in names:
            p = Path(d) / n
            if n.startswith('._') or n == '.DS_Store':
                continue                      # Finder's files on a FAT volume, not OpenCore's
            h = hashlib.sha256()
            with open(p, 'rb') as f:
                for block in iter(lambda: f.read(1 << 20), b''):
                    h.update(block)
            out[str(p.relative_to(root))] = h.hexdigest()
    return out


def plan(host, source, target):
    """Check SOURCE and TARGET; returns (source device, its info, target device, its info)."""
    src, sinfo = _partition(host, source, 'from')
    dst, dinfo = _partition(host, target, 'to')
    if sinfo.get('ParentWholeDisk') == dinfo.get('ParentWholeDisk'):
        raise Refused('%s and %s are on the same disk' % (src, dst))
    whole = _info(host, dinfo.get('ParentWholeDisk') or dst.rsplit('s', 1)[0])
    if not whole.get('Internal') or whole.get('Removable') or whole.get('RemovableMedia') or whole.get('Ejectable'):
        raise Refused('%s is not on an internal, fixed disk (%s); copy-esp writes only the internal disk'
                      % (dst, whole.get('MediaName') or whole.get('DeviceIdentifier')))
    return src, sinfo, dst, dinfo


def copy_esp(a, c, host, now=time.strftime):
    """macOS27Tool copy-esp --from DEV --to DEV [--dry-run] [--no-bless] [--confirm WORD]. 0 when copied."""
    try:
        src, sinfo, dst, dinfo = plan(host, a.source, a.target)
    except Refused as e:
        c.item('copy-esp  %s' % e, 'steps', ok=False)
        return 2
    c.item('from  /dev/%s (%s)' % (src, sinfo.get('MediaName') or sinfo.get('IORegistryEntryName') or 'EFI'), 'steps')
    c.item('to    /dev/%s, the internal disk\'s EFI partition' % dst, 'steps')
    mounted = []
    try:
        sroot, here = _mount(host, src, sinfo, writable=False)
        here and mounted.append(src)
        for need in (OPENCORE, CONFIG):
            if not (sroot / need).is_file():
                c.item('copy-esp  /dev/%s has no %s: not an OpenCore EFI' % (src, need), 'steps', ok=False)
                return 2
        want = files(sroot)
        if a.dry_run:
            c.item('dry run: would move what /dev/%s holds aside, copy %d files, compare them and %s'
                   % (dst, len(want), 'leave the start-up disk' if a.no_bless else 'set it as the start-up disk'), 'steps')
            return 0
        given = getattr(a, 'confirm', None)
        c.item('Copy the OpenCore EFI of /dev/%s onto /dev/%s; what /dev/%s holds is moved aside, not removed.'
               % (src, dst, dst), 'steps')
        answer = given if given is not None else c.ask('Type COPY to continue: ')
        if (answer or '').strip() != 'COPY':
            c.item('copy-esp  not confirmed: nothing written', 'steps', ok=False)
            return 1
        droot, here = _mount(host, dst, dinfo, writable=True)
        here and mounted.append(dst)
        old = [p for p in droot.iterdir() if not p.name.startswith('.') and not p.name.startswith('EFI-before-copy-')]
        if old:
            aside = droot / ('EFI-before-copy-' + now('%Y%m%d-%H%M%S'))
            aside.mkdir()
            for p in old:
                p.rename(aside / p.name)
            c.item('moved aside  %s -> %s' % (', '.join(sorted(p.name for p in old)), aside.name), 'steps', ok=True)
        r = host.run(list(DITTO) + [str(sroot / 'EFI'), str(droot / 'EFI')], check=False, timeout=600)
        if r.returncode != 0:
            c.item('copy  ditto failed (%d): %s' % (r.returncode, (r.stderr or b'').decode(errors='replace').strip()[:200]),
                   'steps', ok=False)
            return 3
        got = files(droot)
        differ = sorted(k for k in set(want) | set(got) if want.get(k) != got.get(k))
        if differ:
            c.item('compare  %d of %d files differ: %s' % (len(differ), len(want), ', '.join(differ[:5])), 'steps', ok=False)
            return 3
        c.item('compare  %d files, same sha256 on both' % len(want), 'steps', ok=True)
        if a.no_bless:
            return 0
        r = host.run(['bless', '--mount', str(droot), '--setBoot', '--file', str(droot / OPENCORE)], check=False)
        if r.returncode != 0:
            c.item('start-up disk  bless failed (%d); the copy is complete: choose OpenCore on /dev/%s in the '
                   'boot picker' % (r.returncode, dst), 'steps', ok=False)
            return 4
        c.item('start-up disk  OpenCore on /dev/%s' % dst, 'steps', ok=True)
        return 0
    except Refused as e:
        c.item('copy-esp  %s' % e, 'steps', ok=False)
        return 2
    finally:
        for d in reversed(mounted):
            host.run(['diskutil', 'unmount', d], check=False)
