// localHeart-update.exe : attend que FL soit fermé, puis lance l'installateur de la nouvelle version.
// Usage : localHeart-update.exe <pid de FL> <localHeart-Setup.exe> <plugin installé> [--sans-question]
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <restartmanager.h>
#include <shellapi.h>
#include <string>

/** Le plugin est-il encore chargé par un programme (un autre FL, par exemple) ? */
static bool inUse (const wchar_t* file)
{
    DWORD session = 0;
    WCHAR key[CCH_RM_SESSION_KEY + 1] {};
    if (RmStartSession (&session, 0, key) != ERROR_SUCCESS) return false;
    bool used = false;
    if (RmRegisterResources (session, 1, &file, 0, nullptr, 0, nullptr) == ERROR_SUCCESS)
    {
        UINT needed = 0, count = 0;
        DWORD reasons = 0;
        const DWORD r = RmGetList (session, &needed, &count, nullptr, &reasons);
        used = r == ERROR_MORE_DATA || needed > 0;
    }
    RmEndSession (session);
    return used;
}

int WINAPI wWinMain (HINSTANCE, HINSTANCE, PWSTR, int)
{
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW (GetCommandLineW(), &argc);
    if (argv == nullptr || argc < 4) return 2;
    const std::wstring setup = argv[2];
    const bool quiet = argc > 4 && std::wstring (argv[4]) == L"--sans-question";

    // Un seul à la fois, même avec plusieurs FL ouverts
    HANDLE mutex = CreateMutexW (nullptr, TRUE, L"Local\\localHeartUpdate");
    if (mutex == nullptr || GetLastError() == ERROR_ALREADY_EXISTS) return 0;

    if (HANDLE host = OpenProcess (SYNCHRONIZE, FALSE, (DWORD) _wtoi (argv[1])))
    {
        WaitForSingleObject (host, INFINITE);
        CloseHandle (host);
    }
    while (inUse (argv[3])) Sleep (2000);

    // Mises à jour coupées entre-temps : le fichier a été effacé
    if (GetFileAttributesW (setup.c_str()) == INVALID_FILE_ATTRIBUTES) return 0;

    if (! quiet && MessageBoxW (nullptr,
                                L"Une nouvelle version de localHeart est prête.\n\n"
                                L"Clique sur OK pour l'installer : Windows va te demander l'autorisation.\n"
                                L"Annuler : elle te sera reproposée la prochaine fois.",
                                L"localHeart", MB_OKCANCEL | MB_ICONINFORMATION | MB_SETFOREGROUND | MB_TOPMOST) != IDOK)
        return 0;
    while (inUse (argv[3])) Sleep (2000);   // FL rouvert pendant la question

    SHELLEXECUTEINFOW ex {};
    ex.cbSize = sizeof (ex);
    ex.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    ex.lpVerb = L"runas";
    ex.lpFile = setup.c_str();
    // Ne jamais fermer un programme de force ni redémarrer le PC
    ex.lpParameters = L"/SILENT /SUPPRESSMSGBOXES /NORESTART /NOCLOSEAPPLICATIONS /SP-";
    ex.nShow = SW_SHOWNORMAL;
    if (! ShellExecuteExW (&ex) || ex.hProcess == nullptr) return 1;
    WaitForSingleObject (ex.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess (ex.hProcess, &code);
    CloseHandle (ex.hProcess);
    if (code == 0) DeleteFileW (setup.c_str());
    return (int) code;
}
