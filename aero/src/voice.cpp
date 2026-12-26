#include "voice.hpp"
#include <fstream>
#ifdef _WIN32
#include <windows.h>
#endif

namespace ac {
#ifdef _WIN32
static HANDLE process = nullptr;
bool playVoices(const std::vector<std::string>& lines) {
    stopVoices();
    std::ofstream f("cvr_play.ps1");
    f << "Add-Type -AssemblyName System.Speech\n$s = New-Object System.Speech.Synthesis.SpeechSynthesizer\n"
         "$v = @($s.GetInstalledVoices() | ForEach-Object { $_.VoiceInfo.Name })\n"
         "function T($i,$r,$vol,$text){ $s.SelectVoice($v[$i % $v.Count]); $s.Rate=$r; $s.Volume=$vol; if($r -ge 4){ [console]::Beep(950,180); [console]::Beep(700,180) }; $p = if($r -ge 4){'+35%'}elseif($r -ge 2){'+8%'}else{'-4%'}; $t=[Security.SecurityElement]::Escape($text); $s.SpeakSsml("<speak version='1.0' xmlns='http://www.w3.org/2001/10/synthesis' xml:lang='en-US'><voice name='$($v[$i % $v.Count])'><prosody pitch='$p'>$t</prosody></voice></speak>"); Start-Sleep -Milliseconds (Get-Random -Min 80 -Max 500) }\n";
    for (size_t i = lines.size() > 40 ? lines.size() - 40 : 0; i < lines.size(); ++i) {
        const size_t a = lines[i].find("] "), b = lines[i].find(": ", a == std::string::npos ? 0 : a);
        if (a == std::string::npos || b == std::string::npos) continue;
        const std::string who = lines[i].substr(a + 2, b - a - 2);
        std::string text;
        for (char c : lines[i].substr(b + 2)) { if (c == '\'') text += '\''; text += c; }
        if (who == "CAM" || text.empty() || text[0] == '(') continue;
        const bool urgent = text.find('!') != std::string::npos;
        const int voice = who.find("F/O") != std::string::npos || who == "GPWS" ? 1 : 0;
        const int rate = urgent ? 4 : (who == "TWR" ? 2 : 0);
        f << "T " << voice << ' ' << rate << ' ' << (who == "TWR" ? 70 : 100) << " '" << text << "'\n";
    }
    f.close();
    STARTUPINFOA si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    char cmd[] = "powershell.exe -NoProfile -ExecutionPolicy Bypass -File cvr_play.ps1";
    if (!CreateProcessA(nullptr, cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return false;
    CloseHandle(pi.hThread);
    process = pi.hProcess;
    return true;
}
void stopVoices() {
    if (!process) return;
    TerminateProcess(process, 0);
    CloseHandle(process);
    process = nullptr;
}
bool voicesPlaying() { return process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT; }
#else
bool playVoices(const std::vector<std::string>&) { return false; } // speech is Windows-only
void stopVoices() {}
bool voicesPlaying() { return false; }
#endif
}
