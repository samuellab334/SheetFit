"""Build the Windows x64 desktop app using GCC and GNU binutils on Linux."""
from collections import defaultdict
import json
from pathlib import Path
import struct
import subprocess
import sys

from icon_resource import attach_icon

ROOT = Path(__file__).resolve().parent
PROJECT = ROOT.parent if ROOT.name == "src" else ROOT
WORK = PROJECT / "build"
WORK.mkdir(exist_ok=True)
DEST = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else PROJECT / "SheetFit.exe"

LIBRARIES = {
    "SETUPAPI.dll": "SetupDiGetClassDevsW SetupDiEnumDeviceInfo SetupDiGetDeviceInstanceIdW SetupDiGetDeviceRegistryPropertyW SetupDiDestroyDeviceInfoList SetupDiOpenDevRegKey",
    "ADVAPI32.dll": "RegQueryValueExW RegCloseKey",
    "OLE32.dll": "CLSIDFromString",
    "CFGMGR32.dll": "CM_Get_Device_Interface_List_SizeW CM_Get_Device_Interface_ListW",
    "WINUSB.dll": "WinUsb_Initialize WinUsb_QueryInterfaceSettings WinUsb_QueryPipe WinUsb_Free WinUsb_ControlTransfer WinUsb_SetPipePolicy WinUsb_WritePipe WinUsb_ReadPipe",
    "COMCTL32.dll": "InitCommonControlsEx",
    "KERNEL32.dll": "GetTickCount GetLastError GetTempPathW GetTempFileNameW RemoveDirectoryW CreateThread WaitForSingleObject QueryPerformanceCounter QueryPerformanceFrequency GetModuleHandleW ExitProcess CreateFileW CloseHandle MoveFileExW ReplaceFileW DeleteFileW GetFileAttributesW WriteFile ReadFile PeekNamedPipe Sleep GetModuleFileNameW GetSystemDirectoryW GetCurrentProcessId CreateProcessW",
    "BCRYPT.dll": "BCryptOpenAlgorithmProvider BCryptHash BCryptCloseAlgorithmProvider",
    "USER32.dll": """GetParent GetDlgItem PostMessageW CreatePopupMenu AppendMenuW DestroyMenu TrackPopupMenu GetWindowRect DrawFocusRect DrawTextW GetFocus ScreenToClient SetCapture SetFocus ReleaseCapture SetTimer KillTimer RegisterClassExW CreateWindowExW DefWindowProcW ShowWindow
        UpdateWindow GetMessageW TranslateMessage DispatchMessageW PostQuitMessage
        LoadCursorW LoadIconW SendMessageW SetWindowTextW GetWindowTextW EnableWindow MoveWindow
        InvalidateRect GetClientRect BeginPaint EndPaint FillRect MessageBoxW""",
    "GDI32.dll": """CreateFontW SetBkColor SetTextColor SetBkMode GetStockObject CreateSolidBrush CreatePen SelectObject DeleteObject
        MoveToEx LineTo Polygon StretchDIBits SetStretchBltMode SetBrushOrgEx""",
    "COMDLG32.dll": "GetOpenFileNameW GetSaveFileNameW CommDlgExtendedError",
    "SHELL32.dll": "DragAcceptFiles DragQueryFileW DragFinish ShellExecuteW",
    "WINHTTP.dll": "WinHttpOpen WinHttpConnect WinHttpOpenRequest WinHttpSetTimeouts WinHttpSendRequest WinHttpReceiveResponse WinHttpReadData WinHttpQueryHeaders WinHttpCloseHandle",
    "msvcrt.dll": """_wfopen _wremove _snprintf malloc pow log10 floor ceil memset abs sqrt atan2 calloc cos fabs fclose ferror fread fwrite fgets
        fmod fprintf fputs free fputc ftell fseek memcpy memmove qsort realloc sin strcmp strcpy strlen strcspn strspn strstr
        strtod strtol strncmp memcmp""",
}

def run(*args):
    return subprocess.check_output(args, cwd=WORK, text=True)

view = (ROOT / "press_brake.html").read_text(encoding="utf-8-sig")
view = view.replace("/* BRAKE_MODEL */", (ROOT / "brake_model.js").read_text(encoding="utf-8-sig"))
(WORK / "brake_view.inc").write_text("\n".join(json.dumps(line) for line in view.splitlines(True)))
lines = (ROOT / "cutlist.ps1").read_text().splitlines()
lines = [line.strip() + "\n" for line in lines if line.strip() and not line.lstrip().startswith("#")]
if len("".join(lines)) + 2 * 260 + 32 > 12252:
    raise ValueError("Cut-list importer exceeds the Windows command line budget")
(WORK / "cutlist_script.inc").write_text("\n".join("u" + json.dumps(line) for line in lines) + "\n")
# The PE contains local import thunks. Resolve function pointers directly in
# this image rather than through an ELF global offset table.
(WORK / "pe_build.h").write_text("#pragma GCC visibility push(hidden)\n#define snprintf _snprintf\n")
objects = []
for source in ["nest", "nc_check", "cam", "sim", "sim_render", "offline_send", "router_usb", "stock_pdf", "update", "win"]:
    obj = source + ".o"
    run("gcc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-mabi=ms",
        "-mno-red-zone", "-fpie", "-ffreestanding", "-fno-ident", "-fno-asynchronous-unwind-tables",
        "-fno-stack-protector", "-fno-jump-tables", "-I", str(WORK), "-include", "pe_build.h", "-c", str(ROOT / (source + ".c")), "-o", obj)
    objects.append(obj)

symbols = run("nm", *objects)
undefined = set()
defined = set()
for row in symbols.splitlines():
    fields = row.split()
    if len(fields) == 2 and fields[0] == "U":
        undefined.add(fields[1])
    if len(fields) == 3:
        defined.add(fields[2])
needed = undefined - defined
by_dll = defaultdict(list)
for library, names in LIBRARIES.items():
    by_dll[library] = [name for name in names.split() if name in needed]
if needed != {name for names in by_dll.values() for name in names}:
    raise RuntimeError("Unexpected unresolved symbols: " + repr(needed))

# GNU ld consumes the ELF machine code and lays out a PE image. Reserve a section
# for the loader's import descriptors and point each assembly thunk to its IAT slot.
asm = [".data", ".quad entry", ".text"]
for name in sorted(needed):
    asm.extend([f".globl {name}", f"{name}:", f"jmp *__imp_{name}(%rip)"])
asm.extend(['.section .winimp,"aw",@progbits', ".balign 8", ".globl iat_start", "iat_start:"])
for names in by_dll.values():
    for name in names:
        asm.extend([f"__imp_{name}:", ".quad 0"])
    asm.append(".quad 0")
asm.extend([".globl iat_end", "iat_end:", ".space 8192"])
(WORK / "imports.s").write_text("\n".join(asm) + "\n")
run("as", "--64", "imports.s", "-o", "imports.o")
run("ld", "-mi386pep", "--subsystem", "windows:6.0", "--entry", "entry",
    "--stack", "0x800000,0x100000", "--no-insert-timestamp", "-o", "raw.exe", *objects, "imports.o")

image = bytearray((WORK / "raw.exe").read_bytes())
def read(fmt, offset):
    return struct.unpack_from("<" + fmt, image, offset)

def write(fmt, offset, *values):
    struct.pack_into("<" + fmt, image, offset, *values)

pe, = read("I", 0x3c)
section_count, = read("H", pe + 6)
optional_size, = read("H", pe + 20)
optional = pe + 24
sections = optional + optional_size
for i in range(section_count):
    section = sections + 40*i
    if image[section:section+8].rstrip(b"\0") == b".winimp":
        virtual_size, rva, size, raw = read("IIII", section+8)
        break
else:
    raise RuntimeError("Missing import section")
iat_size = sum(8*(len(names)+1) for names in by_dll.values())
desc = raw+iat_size
cursor = desc+20*(len(by_dll)+1)
iat = raw
def add(data, alignment=1):
    global cursor
    cursor = (cursor+alignment-1)//alignment*alignment
    if cursor+len(data) > raw+min(virtual_size,size):
        raise RuntimeError("Import directory overflow")
    offset = cursor
    image[offset:offset+len(data)] = data
    cursor += len(data)
    return rva+offset-raw

for index,(dll,names) in enumerate(by_dll.items()):
    name_rva = add(dll.encode()+b"\0")
    addresses = [add(b"\0\0"+name.encode()+b"\0",2) for name in names]+[0]
    lookup_rva = add(struct.pack("<"+"Q"*len(addresses),*addresses),8)
    write("Q"*len(addresses),iat,*addresses)
    write("IIIII",desc+20*index,lookup_rva,0,0,name_rva,rva+iat-raw)
    iat += 8*len(addresses)
write("II",optional+112+8,rva+desc-raw,20*(len(by_dll)+1))
write("II",optional+112+8*12,rva,iat_size)
write("I",optional+64,0)
DEST.write_bytes(attach_icon(image, (ROOT / "SheetFit.ico").read_bytes()))
