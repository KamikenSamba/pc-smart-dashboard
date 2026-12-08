#include <windows.h>
#include <shlobj.h>

#include <string>
#include <string_view>

namespace {

std::wstring knownFolder(REFKNOWNFOLDERID id) {
  PWSTR path = nullptr;
  if (FAILED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT_PATH, nullptr, &path))) return {};
  const std::wstring result(path);
  CoTaskMemFree(path);
  return result;
}

void addEnvironment(std::wstring& environment, std::wstring_view key, std::wstring_view value) {
  environment.append(key).append(L"=").append(value).push_back(L'\0');
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  int argc = 0;
  LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (argv == nullptr) return 9;
  const bool once = argc == 2 && std::wstring_view(argv[1]) == L"--once";
  const bool validMode = argc == 1 || once;
  LocalFree(argv);
  if (!validMode) return 9;
  wchar_t windowsBuffer[MAX_PATH]{};
  const UINT copied = GetSystemWindowsDirectoryW(windowsBuffer, MAX_PATH);
  if (copied == 0 || copied >= MAX_PATH) return 5;
  const std::wstring windows(windowsBuffer, copied);
  const auto programs = knownFolder(FOLDERID_ProgramFiles);
  const auto data = knownFolder(FOLDERID_ProgramData);
  if (programs.empty() || data.empty()) return 5;
  const auto app = programs + L"\\PCSmartDashboard\\CpuSensorCollector";
  const auto runtime = programs + L"\\dotnet";
  const auto host = runtime + L"\\dotnet.exe";

  // Start the managed runtime with a fresh environment, including before CLR
  // startup hooks or profilers could be loaded from the user's environment.
  std::wstring environment;
  addEnvironment(environment, L"DOTNET_CLI_TELEMETRY_OPTOUT", L"1");
  addEnvironment(environment, L"PATH", windows + L"\\System32;" + windows + L";" + runtime);
  addEnvironment(environment, L"ProgramData", data);
  addEnvironment(environment, L"ProgramFiles", programs);
  addEnvironment(environment, L"SystemRoot", windows);
  addEnvironment(environment, L"TEMP", app);
  addEnvironment(environment, L"TMP", app);
  addEnvironment(environment, L"windir", windows);
  environment.push_back(L'\0');

  std::wstring command = L"\"" + host + L"\" exec \"" + app + L"\\CpuSensorCollector.dll\"";
  if (once) command += L" --once";
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION child{};
  HANDLE job = CreateJobObjectW(nullptr, nullptr);
  if (job == nullptr) return 6;
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
  limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits))) {
    CloseHandle(job);
    return 6;
  }
  if (!CreateProcessW(host.c_str(), command.data(), nullptr, nullptr, FALSE,
                      CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED, environment.data(),
                      app.c_str(), &startup, &child)) {
    CloseHandle(job);
    return 6;
  }
  // Task Scheduler may stop only the task action. Closing its job also stops
  // the collector so it cannot keep publishing behind a disabled task.
  if (!AssignProcessToJobObject(job, child.hProcess) || ResumeThread(child.hThread) == DWORD(-1)) {
    TerminateProcess(child.hProcess, 6);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    CloseHandle(job);
    return 6;
  }
  CloseHandle(child.hThread);
  DWORD result = 7;
  if (WaitForSingleObject(child.hProcess, INFINITE) == WAIT_OBJECT_0) {
    GetExitCodeProcess(child.hProcess, &result);
  }
  CloseHandle(child.hProcess);
  CloseHandle(job);
  return static_cast<int>(result);
}
