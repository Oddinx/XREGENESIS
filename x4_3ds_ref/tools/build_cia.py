"""Package native/3ds/mmx4_3ds.elf and the game assets into a self-contained CIA.

The assets (content, music, sfx and the lower panel atlas) are staged under
build/native-3ds/cia-romfs and embedded as the CIA's RomFS, so the title runs
after a plain FBI install without copying files to the SD card.
"""
import os
import shutil
import struct
import subprocess
import sys
import urllib.request
import wave
import zipfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
APP = ROOT / 'native/3ds'
BUILD = ROOT / 'build/native-3ds'
TOOLS = BUILD / 'cia-tools'
ROMFS = BUILD / 'cia-romfs'
WORK = BUILD / 'cia-work'
ELF = APP / 'mmx4_3ds.elf'
NO_ASSETS = '--no-assets' in sys.argv[1:]
OUTPUT = APP / ('mmx4_3ds_test.cia' if NO_ASSETS else 'mmx4_3ds.cia')
ASSETS = ROOT / 'build/native'
DEVKITPRO_TOOLS = Path('C:/devkitPro/tools/bin')

MAKEROM_URL = 'https://github.com/3DSGuy/Project_CTR/releases/download/makerom-v0.19.0/makerom-v0.19.0-win_x86_64.zip'
# Steveice10/bannertool no longer publishes releases; the maintained fork
# carstene1ns/3ds-bannertool ships the same command line for Windows.
BANNERTOOL_URL = 'https://github.com/carstene1ns/3ds-bannertool/releases/download/1.2.3/bannertool-1.2.3-windows.zip'

TITLE = 'Mega Man X4'
DESCRIPTION = 'Mega Man X4'
AUTHOR = 'Capcom'
UNIQUE_ID = '0xF4840'
# 64MB is the only application mode a retail Old 3DS has. Azahar boots a
# .3dsx in its 96MB mode; pass --system-mode=96MB to match that when testing.
SYSTEM_MODE = next((a.split('=', 1)[1] for a in sys.argv[1:] if a.startswith('--system-mode=')), '64MB')


def find_tool(name):
    exe = name + '.exe'
    for folder in (TOOLS, DEVKITPRO_TOOLS):
        for candidate in (folder / exe, *folder.rglob(exe)) if folder.is_dir() else ():
            if candidate.is_file():
                return candidate
    found = shutil.which(name)
    return Path(found) if found else None


def download_tool(name, url):
    TOOLS.mkdir(parents=True, exist_ok=True)
    archive = TOOLS / (name + '.zip')
    print(f'downloading {url}')
    request = urllib.request.Request(url, headers={'User-Agent': 'mmx4-build'})
    with urllib.request.urlopen(request) as response, open(archive, 'wb') as out:
        shutil.copyfileobj(response, out)
    with zipfile.ZipFile(archive) as zf:
        zf.extractall(TOOLS)
    tool = find_tool(name)
    if not tool:
        raise SystemExit(f'{name}.exe was not found in {url}')
    return tool


def ensure_tool(name, url):
    return find_tool(name) or download_tool(name, url)


def write_png(path, width, height, pixel):
    rows = bytearray()
    for y in range(height):
        rows.append(0)
        for x in range(width):
            rows.extend(pixel(x, y))

    def chunk(tag, data):
        body = tag + data
        return struct.pack('>I', len(data)) + body + struct.pack('>I', zlib.crc32(body))

    header = struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0)
    path.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header) +
                     chunk(b'IDAT', zlib.compress(bytes(rows), 9)) + chunk(b'IEND', b''))


def render_art(icon, banner):
    from PIL import Image, ImageDraw, ImageFont
    fonts = Path('C:/Windows/Fonts')

    def font(size):
        for name in ('impact.ttf', 'arialbd.ttf'):
            if (fonts / name).is_file():
                return ImageFont.truetype(str(fonts / name), size)
        return ImageFont.load_default()

    def emblem(draw, cx, cy, r):
        # Blue disc, white rim, red X with a light inner stroke.
        draw.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(10, 20, 90), outline=(255, 255, 255), width=max(1, r // 12))
        k = int(r * 0.58)
        for colour, w in (((0, 0, 0), r // 3 + 3), ((225, 25, 35), r // 3), ((255, 160, 150), max(1, r // 9))):
            draw.line((cx - k, cy - k, cx + k, cy + k), fill=colour, width=w)
            draw.line((cx - k, cy + k, cx + k, cy - k), fill=colour, width=w)

    def gradient(w, h, top, bottom):
        im = Image.new('RGBA', (w, h))
        d = ImageDraw.Draw(im)
        for y in range(h):
            t = y / (h - 1)
            d.line((0, y, w, y), fill=tuple(int(top[i] + (bottom[i] - top[i]) * t) for i in range(3)) + (255,))
        return im

    def outlined(draw, xy, text, f, fill):
        x, y = xy
        for dx in (-2, -1, 0, 1, 2):
            for dy in (-2, -1, 0, 1, 2):
                draw.text((x + dx, y + dy), text, font=f, fill=(0, 0, 0))
        draw.text(xy, text, font=f, fill=fill)

    # Icon, drawn at 4x and reduced so the edges stay crisp.
    big = gradient(192, 192, (30, 60, 160), (5, 10, 50))
    d = ImageDraw.Draw(big)
    emblem(d, 96, 96, 84)
    big.resize((48, 48), Image.LANCZOS).save(icon)

    # Banner.
    im = gradient(256, 128, (20, 50, 150), (4, 8, 40))
    d = ImageDraw.Draw(im)
    for i in range(-128, 256, 32):
        d.polygon([(i, 128), (i + 16, 128), (i + 80, 0), (i + 64, 0)], fill=(25, 60, 170))
    emblem(d, 60, 60, 46)
    size = 36
    while d.textlength('MEGA MAN', font=font(size)) > 130 and size > 12:
        size -= 1
    outlined(d, (114, 20), 'MEGA MAN', font(size), (255, 255, 255))
    outlined(d, (114, 58), 'X4', font(52), (235, 40, 45))
    d.rectangle((0, 112, 255, 127), fill=(0, 0, 0))
    d.text((8, 112), 'CAPCOM', font=font(13), fill=(255, 255, 255))
    im.save(banner)

def make_art():
    WORK.mkdir(parents=True, exist_ok=True)

    icon = WORK / 'icon.png'
    banner = WORK / 'banner.png'
    override = APP / 'assets'
    if (override / 'X4Icon.png').is_file() and (override / 'X4Banner.png').is_file():
        from PIL import Image
        im = Image.open(override / 'X4Icon.png').convert('RGBA')
        side = min(im.size)
        l, t = (im.width - side) // 2, (im.height - side) // 2
        im.crop((l, t, l + side, t + side)).resize((48, 48), Image.LANCZOS).save(icon)
        bn = Image.open(override / 'X4Banner.png').convert('RGBA')
        bn = bn.crop(bn.split()[3].getbbox())
        sc = min(240 / bn.width, 120 / bn.height)
        bn = bn.resize((max(1, round(bn.width * sc)), max(1, round(bn.height * sc))), Image.LANCZOS)
        canvas = Image.new('RGBA', (256, 128), (0, 0, 0, 0))
        canvas.alpha_composite(bn, ((256 - bn.width) // 2, (128 - bn.height) // 2))
        canvas.save(banner)
        print('art: X4Icon.png / X4Banner.png')
    elif (override / 'icon.png').is_file() and (override / 'banner.png').is_file():
        shutil.copyfile(override / 'icon.png', icon)
        shutil.copyfile(override / 'banner.png', banner)
        print('art: custom override from native/3ds/assets')
    else:
        render_art(icon, banner)
        print('art: rendered Mega Man X4 logo + X emblem')
    audio = WORK / 'silence.wav'
    with wave.open(str(audio), 'wb') as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(32728)
        w.writeframes(b'\x00\x00\x00\x00' * 32728)
    return icon, banner, audio


def build_banner(bannertool, icon, banner, audio):
    banner_bin = WORK / 'banner.bin'
    icon_icn = WORK / 'icon.icn'
    subprocess.run([str(bannertool), 'makebanner', '-i', str(banner), '-a', str(audio),
                    '-o', str(banner_bin)], check=True)
    subprocess.run([str(bannertool), 'makesmdh', '-s', TITLE, '-l', DESCRIPTION, '-p', AUTHOR,
                    '-i', str(icon), '-o', str(icon_icn)], check=True)
    return banner_bin, icon_icn


def place(source, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    if target.exists():
        target.unlink()
    try:
        os.link(source, target)
    except OSError:
        shutil.copyfile(source, target)


def stage_romfs():
    if ROMFS.exists():
        shutil.rmtree(ROMFS)
    ROMFS.mkdir(parents=True)
    count = size = 0
    for folder, source in () if NO_ASSETS else (('content', ASSETS / 'full-content'),
                           ('music', ASSETS / 'full-audio/music'),
                           ('sfx', ASSETS / 'full-audio/sfx')):
        if not source.is_dir():
            raise SystemExit(f'missing asset folder: {source}')
        for item in sorted(source.rglob('*')):
            if item.is_file():
                place(item, ROMFS / 'mmx4' / folder / item.relative_to(source))
                count += 1
                size += item.stat().st_size
    atlas = APP / 'romfs_src/ui/lower-ui.dat'
    place(atlas, ROMFS / 'ui/lower-ui.dat')
    print(f'staged {count} asset files, {size / 1048576:.1f} MiB')


RSF = '''BasicInfo:
  Title                   : "{title}"
  CompanyCode             : "00"
  ProductCode             : "CTR-P-MMX4"
  ContentType             : Application
  Logo                    : Homebrew

RomFs:
  RootPath                : "{romfs}"

TitleInfo:
  Category                : Application
  UniqueId                : {unique_id}

Option:
  UseOnSD                 : true
  FreeProductCode         : true
  MediaFootPadding        : false
  EnableCrypt             : false
  EnableCompress          : false

AccessControlInfo:
  CoreVersion                   : 2
  DescVersion                   : 2
  ReleaseKernelMajor            : "02"
  ReleaseKernelMinor            : "33"
  UseExtSaveData                : false
  FileSystemAccess:
   - DirectSdmc
   - DirectSdmcWrite

  MemoryType                    : Application
  SystemMode                    : {system_mode}
  IdealProcessor                : 0
  AffinityMask                  : 1
  Priority                      : 16
  MaxCpu                        : 0x9E
  HandleTableSize               : 0x200
  DisableDebug                  : false
  EnableForceDebug              : false
  CanWriteSharedPage            : true
  CanUsePrivilegedPriority      : false
  CanUseNonAlphabetAndNumber    : true
  PermitMainFunctionArgument    : true
  CanShareDeviceMemory          : false
  RunnableOnSleep               : false
  SpecialMemoryArrange          : false

  SystemModeExt                 : Legacy
  CpuSpeed                      : 268MHz
  EnableL2Cache                 : false
  CanAccessCore2                : false

  IORegisterMapping:
   - 1ff00000-1ff7ffff
  MemoryMapping:
   - 1f000000-1f5fffff:r

  SystemCallAccess: 
    ControlMemory: 1
    QueryMemory: 2
    ExitProcess: 3
    GetProcessAffinityMask: 4
    SetProcessAffinityMask: 5
    GetProcessIdealProcessor: 6
    SetProcessIdealProcessor: 7
    CreateThread: 8
    ExitThread: 9
    SleepThread: 10
    GetThreadPriority: 11
    SetThreadPriority: 12
    GetThreadAffinityMask: 13
    SetThreadAffinityMask: 14
    GetThreadIdealProcessor: 15
    SetThreadIdealProcessor: 16
    GetCurrentProcessorNumber: 17
    Run: 18
    CreateMutex: 19
    ReleaseMutex: 20
    CreateSemaphore: 21
    ReleaseSemaphore: 22
    CreateEvent: 23
    SignalEvent: 24
    ClearEvent: 25
    CreateTimer: 26
    SetTimer: 27
    CancelTimer: 28
    ClearTimer: 29
    CreateMemoryBlock: 30
    MapMemoryBlock: 31
    UnmapMemoryBlock: 32
    CreateAddressArbiter: 33
    ArbitrateAddress: 34
    CloseHandle: 35
    WaitSynchronization1: 36
    WaitSynchronizationN: 37
    SignalAndWait: 38
    DuplicateHandle: 39
    GetSystemTick: 40
    GetHandleInfo: 41
    GetSystemInfo: 42
    GetProcessInfo: 43
    GetThreadInfo: 44
    ConnectToPort: 45
    SendSyncRequest1: 46
    SendSyncRequest2: 47
    SendSyncRequest3: 48
    SendSyncRequest4: 49
    SendSyncRequest: 50
    OpenProcess: 51
    OpenThread: 52
    GetProcessId: 53
    GetProcessIdOfThread: 54
    GetThreadId: 55
    GetResourceLimit: 56
    GetResourceLimitLimitValues: 57
    GetResourceLimitCurrentValues: 58
    GetThreadContext: 59
    Break: 60
    OutputDebugString: 61
    ControlPerformanceCounter: 62
    CreatePort: 71
    CreateSessionToPort: 72
    CreateSession: 73
    AcceptSession: 74
    ReplyAndReceive1: 75
    ReplyAndReceive2: 76
    ReplyAndReceive3: 77
    ReplyAndReceive4: 78
    ReplyAndReceive: 79
    BindInterrupt: 80
    UnbindInterrupt: 81
    InvalidateProcessDataCache: 82
    StoreProcessDataCache: 83
    FlushProcessDataCache: 84
    StartInterProcessDma: 85
    StopDma: 86
    GetDmaState: 87
    RestartDma: 88
    DebugActiveProcess: 96
    BreakDebugProcess: 97
    TerminateDebugProcess: 98
    GetProcessDebugEvent: 99
    ContinueDebugEvent: 100
    GetProcessList: 101
    GetThreadList: 102
    GetDebugThreadContext: 103
    SetDebugThreadContext: 104
    QueryDebugProcessMemory: 105
    ReadProcessMemory: 106
    WriteProcessMemory: 107
    SetHardwareBreakPoint: 108
    GetDebugThreadParam: 109
    ControlProcessMemory: 112
    MapProcessMemory: 113
    UnmapProcessMemory: 114
    CreateCodeSet: 115
    CreateProcess: 117
    TerminateProcess: 118
    SetProcessResourceLimits: 119
    CreateResourceLimit: 120
    SetResourceLimitValues: 121
    AddCodeSegment: 122
    Backdoor: 123
    KernelSetState: 124
    QueryProcessMemory: 125



  ServiceAccessControl:
   - APT:U
   - ac:u
   - am:net
   - cfg:u
   - dsp::DSP
   - fs:USER
   - gsp::Gpu
   - gsp::Lcd
   - hid:USER
   - http:C
   - ndm:u
   - nwm::EXT
   - nwm::UDS
   - ptm:sysm
   - ptm:u
   - pxi:dev
   - soc:U
   - ssl:C

SystemControlInfo:
  SaveDataSize: 0KB
  RemasterVersion: 0
  StackSize: 0x40000
  # Modules that run services listed above should be included below
  # Maximum 48 dependencies
  # <module name>:<module titleid>
  Dependency: 
    ac: 0x0004013000002402

    am: 0x0004013000001502
    boss: 0x0004013000003402
    camera: 0x0004013000001602
    cecd: 0x0004013000002602
    cfg: 0x0004013000001702
    codec: 0x0004013000001802
    csnd: 0x0004013000002702
    dlp: 0x0004013000002802
    dsp: 0x0004013000001a02
    friends: 0x0004013000003202
    gpio: 0x0004013000001b02
    gsp: 0x0004013000001c02
    hid: 0x0004013000001d02
    http: 0x0004013000002902
    i2c: 0x0004013000001e02
    ir: 0x0004013000003302
    mcu: 0x0004013000001f02
    mic: 0x0004013000002002
    ndm: 0x0004013000002b02
    news: 0x0004013000003502

    nim: 0x0004013000002c02
    nwm: 0x0004013000002d02
    pdn: 0x0004013000002102
    ps: 0x0004013000003102
    ptm: 0x0004013000002202

    ro: 0x0004013000003702
    socket: 0x0004013000002e02
    spi: 0x0004013000002302
    ssl: 0x0004013000002f02
'''


def main():
    if not ELF.is_file():
        raise SystemExit(f'{ELF} is missing: run build_3ds.py first')
    makerom = ensure_tool('makerom', MAKEROM_URL)
    bannertool = ensure_tool('bannertool', BANNERTOOL_URL)
    print(f'makerom:    {makerom}\nbannertool: {bannertool}')

    icon, banner, audio = make_art()
    banner_bin, icon_icn = build_banner(bannertool, icon, banner, audio)

    stage_romfs()
    rsf = WORK / 'mmx4_3ds.rsf'
    rsf.write_text(RSF.format(title=TITLE, romfs=ROMFS.as_posix(), unique_id=UNIQUE_ID, system_mode=SYSTEM_MODE))

    if OUTPUT.exists():
        OUTPUT.unlink()
    subprocess.run([str(makerom), '-f', 'cia', '-o', str(OUTPUT), '-elf', str(ELF),
                    '-rsf', str(rsf), '-target', 't', '-exefslogo', '-banner', str(banner_bin),
                    '-icon', str(icon_icn)], check=True)
    print(f'CIA: {OUTPUT} ({OUTPUT.stat().st_size / 1048576:.1f} MiB)')


if __name__ == '__main__':
    sys.exit(main())
