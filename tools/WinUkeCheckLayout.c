/* SPDX-License-Identifier: AGPL-3.0-or-later */
#include <Windows.h>
#include <winioctl.h>
#include <shellapi.h>

#define SECTOR_SIZE 4096
#define GPT_BYTES (5 * SECTOR_SIZE)

static BYTE expected[GPT_BYTES];
__declspec(align(SECTOR_SIZE)) static BYTE actual[GPT_BYTES];
__declspec(align(8)) static BYTE layout_buffer[32768];

static HANDLE OpenReadOnly(LPCWSTR path) {
    return CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL, OPEN_EXISTING, 0, NULL);
}

static BOOL Failed(LPCSTR reason) {
    DWORD written;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), reason, lstrlenA(reason), &written, NULL);
    return FALSE;
}

static BOOL ReadAt(HANDLE file, LONGLONG offset, BYTE *buffer, DWORD length) {
    LARGE_INTEGER position;
    DWORD count;
    position.QuadPart = offset;
    return SetFilePointerEx(file, position, NULL, FILE_BEGIN) &&
           ReadFile(file, buffer, length, &count, NULL) && count == length;
}

static BOOL CompareGpt(HANDLE drive, LONGLONG lba, LPCWSTR fixture) {
    HANDLE reference = OpenReadOnly(fixture);
    if (reference == INVALID_HANDLE_VALUE) {
        return FALSE;
    }
    BOOL match = ReadAt(reference, 0, expected, GPT_BYTES) &&
                 ReadAt(drive, lba * SECTOR_SIZE, actual, GPT_BYTES);
    CloseHandle(reference);
    if (!match) {
        return FALSE;
    }
    for (DWORD index = 0; index < GPT_BYTES; ++index) {
        if (expected[index] != actual[index]) {
            return FALSE;
        }
    }
    return TRUE;
}

static BOOL MatchPartition(DRIVE_LAYOUT_INFORMATION_EX *layout, DWORD index,
                           LONGLONG first_lba, LONGLONG bytes) {
    for (DWORD i = 0; i < layout->PartitionCount; ++i) {
        PARTITION_INFORMATION_EX *part = &layout->PartitionEntry[i];
        if (part->PartitionNumber == index) {
            return part->PartitionStyle == PARTITION_STYLE_GPT &&
                   part->StartingOffset.QuadPart == first_lba * SECTOR_SIZE &&
                   part->PartitionLength.QuadPart == bytes;
        }
    }
    return FALSE;
}

static BOOL MatchVolume(LPCWSTR name, LONGLONG first_lba, LONGLONG bytes) {
    HANDLE volume = OpenReadOnly(name);
    if (volume == INVALID_HANDLE_VALUE) {
        return FALSE;
    }
    VOLUME_DISK_EXTENTS extents;
    DWORD actual_size;
    BOOL queried = DeviceIoControl(volume, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS,
                                  NULL, 0, &extents, sizeof(extents), &actual_size, NULL);
    CloseHandle(volume);
    return queried && actual_size >= sizeof(extents) && extents.NumberOfDiskExtents == 1 &&
           extents.Extents[0].DiskNumber == 0 &&
           extents.Extents[0].StartingOffset.QuadPart == first_lba * SECTOR_SIZE &&
           extents.Extents[0].ExtentLength.QuadPart == bytes;
}

static BOOL CheckLayout(BOOL assigned) {
    HANDLE disk = OpenReadOnly(L"\\\\.\\PhysicalDrive0");
    if (disk == INVALID_HANDLE_VALUE) {
        return Failed("Cannot open PhysicalDrive0.\r\n");
    }

    DWORD actual_size;
    DRIVE_LAYOUT_INFORMATION_EX *layout = (void *)layout_buffer;
    BOOL primary = CompareGpt(disk, 1, L"X:\\WinUke\\gpt-primary.bin");
    BOOL backup = CompareGpt(disk, 61949947, L"X:\\WinUke\\gpt-backup.bin");
    BOOL queried = DeviceIoControl(disk, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, NULL, 0, layout,
                                   sizeof(layout_buffer), &actual_size, NULL);
    CloseHandle(disk);
    if (!primary || !backup) {
        return Failed(!primary ? "Primary GPT read or comparison failed.\r\n" :
                                 "Backup GPT read or comparison failed.\r\n");
    }
    if (!queried || actual_size < offsetof(DRIVE_LAYOUT_INFORMATION_EX, PartitionEntry) ||
        layout->PartitionStyle != PARTITION_STYLE_GPT ||
        layout->PartitionCount >
            (actual_size - offsetof(DRIVE_LAYOUT_INFORMATION_EX, PartitionEntry)) /
             sizeof(PARTITION_INFORMATION_EX)) {
        return Failed("Windows did not report the expected GPT layout.\r\n");
    }
    if (!MatchPartition(layout, 33, 32455424, 314572800) ||
        !MatchPartition(layout, 34, 32532224, 16777216) ||
        !MatchPartition(layout, 35, 32536320, 9663676416LL) ||
        !MatchPartition(layout, 36, 34895616, 110814539776LL)) {
        return Failed("Windows partition numbers or offsets differ from the verified GPT.\r\n");
    }
    if (!MatchVolume(L"\\\\.\\C:", 32536320, 9663676416LL)) {
        return Failed("C: does not match winstage.\r\n");
    }
    if (!MatchVolume(L"\\\\.\\D:", 34895616, 110814539776LL)) {
        return Failed("D: does not match win11.\r\n");
    }
    if (assigned && !MatchVolume(L"\\\\.\\S:", 32455424, 314572800)) {
        return Failed("S: does not match winesp.\r\n");
    }
    return TRUE;
}

void mainCRTStartup(void) {
    int argc = 0;
    LPWSTR *args = CommandLineToArgvW(GetCommandLineW(), &argc);
    BOOL valid = args && (argc == 1 || (argc == 2 && lstrcmpW(args[1], L"--assigned") == 0));
    BOOL result = valid && CheckLayout(argc == 2);
    LocalFree(args);
    ExitProcess(result ? 0 : 1);
}
