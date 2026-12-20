#include "pch.h"
#include "ReactNativeStdio.h"

namespace winrt::ReactNativeStdio
{
  namespace
  {
    // ───────── 문자열/인코딩 도우미 ─────────
    std::wstring ToWide(std::string const& s)
    {
      if (s.empty()) return {};
      int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
      std::wstring w(n, L'\0');
      MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
      return w;
    }

    std::string ToUtf8(std::wstring const& w)
    {
      if (w.empty()) return {};
      int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
      std::string s(n, '\0');
      WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
      return s;
    }

    std::string LastErrorMessage(DWORD code)
    {
      wchar_t* buf = nullptr;
      DWORD n = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, 0, (LPWSTR)&buf, 0, nullptr);
      std::wstring msg = n ? std::wstring(buf, n) : (L"error " + std::to_wstring(code));
      if (buf) LocalFree(buf);
      while (!msg.empty() && (msg.back() == L'\r' || msg.back() == L'\n' || msg.back() == L' ')) msg.pop_back();
      return ToUtf8(msg);
    }

    const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

    std::string B64Encode(const uint8_t* d, size_t n)
    {
      std::string out;
      out.reserve((n + 2) / 3 * 4);
      size_t i = 0;
      for (; i + 2 < n; i += 3) {
        uint32_t v = (d[i] << 16) | (d[i + 1] << 8) | d[i + 2];
        out += kB64[(v >> 18) & 63]; out += kB64[(v >> 12) & 63];
        out += kB64[(v >> 6) & 63];  out += kB64[v & 63];
      }
      if (n - i == 1) {
        uint32_t v = d[i] << 16;
        out += kB64[(v >> 18) & 63]; out += kB64[(v >> 12) & 63]; out += "==";
      }
      else if (n - i == 2) {
        uint32_t v = (d[i] << 16) | (d[i + 1] << 8);
        out += kB64[(v >> 18) & 63]; out += kB64[(v >> 12) & 63]; out += kB64[(v >> 6) & 63]; out += '=';
      }
      return out;
    }

    bool B64Decode(std::string const& s, std::vector<uint8_t>& out)
    {
      static int8_t table[256];
      static bool init = [] {
        for (auto& t : table) t = -1;
        for (int i = 0; i < 64; i++) table[(uint8_t)kB64[i]] = (int8_t)i;
        return true;
        }();
      (void)init;
      out.clear();
      out.reserve(s.size() / 4 * 3);
      uint32_t buffer = 0;
      int bits = 0;
      for (char c : s) {
        if (c == '=') break;
        int8_t v = table[(uint8_t)c];
        if (v < 0) {
          if (c == '\r' || c == '\n' || c == ' ' || c == '\t') continue;
          return false;
        }
        buffer = (buffer << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
          bits -= 8;
          out.push_back((uint8_t)((buffer >> bits) & 0xff));
          buffer &= (1u << bits) - 1;
        }
      }
      return true;
    }

    // ───────── 환경 변수 ─────────
    struct CiLess {
      bool operator()(std::wstring const& a, std::wstring const& b) const {
        return CompareStringOrdinal(a.c_str(), (int)a.size(), b.c_str(), (int)b.size(), TRUE) == CSTR_LESS_THAN;
      }
    };
    using EnvMap = std::map<std::wstring, std::wstring, CiLess>; // 대소문자 무시 + 정렬 (CreateProcess 권장 형식)

    EnvMap ParentEnv()
    {
      EnvMap env;
      LPWCH block = GetEnvironmentStringsW();
      if (!block) return env;
      for (LPWCH p = block; *p;) {
        std::wstring entry(p);
        p += entry.size() + 1;
        size_t eq = entry.find(L'=', entry[0] == L'=' ? 1 : 0); // "=C:=C:\..." 같은 항목 처리
        if (eq == std::wstring::npos) continue;
        env[entry.substr(0, eq)] = entry.substr(eq + 1);
      }
      FreeEnvironmentStringsW(block);
      return env;
    }

    void MergeEnvJson(EnvMap& env, std::string const& json)
    {
      if (json.empty()) return;
      using namespace winrt::Windows::Data::Json;
      JsonObject obj{ nullptr };
      if (!JsonObject::TryParse(winrt::hstring(ToWide(json)), obj)) return;
      for (auto const& kv : obj) {
        auto value = kv.Value();
        std::wstring key(kv.Key());
        switch (value.ValueType()) {
        case JsonValueType::String: env[key] = std::wstring(value.GetString()); break;
        case JsonValueType::Number:
        case JsonValueType::Boolean: env[key] = std::wstring(value.Stringify()); break;
        default: break;
        }
      }
    }

    std::wstring BuildEnvBlock(EnvMap const& env)
    {
      std::wstring block;
      for (auto const& kv : env) {
        block += kv.first; block += L'='; block += kv.second; block.push_back(L'\0');
      }
      block.push_back(L'\0');
      return block;
    }

    // ───────── 실행 파일 탐색 ─────────
    std::vector<std::wstring> SplitList(std::wstring const& s, wchar_t sep)
    {
      std::vector<std::wstring> out;
      size_t start = 0;
      while (start <= s.size()) {
        size_t end = s.find(sep, start);
        if (end == std::wstring::npos) end = s.size();
        std::wstring part = s.substr(start, end - start);
        if (part.size() >= 2 && part.front() == L'"' && part.back() == L'"') part = part.substr(1, part.size() - 2);
        if (!part.empty()) out.push_back(part);
        start = end + 1;
      }
      return out;
    }

    std::wstring Lower(std::wstring s)
    {
      for (auto& c : s) c = (wchar_t)towlower(c);
      return s;
    }

    bool IsFile(std::wstring const& path)
    {
      DWORD a = GetFileAttributesW(path.c_str());
      return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
    }

    std::wstring ExtOf(std::wstring const& path)
    {
      size_t slash = path.find_last_of(L"\\/");
      size_t dot = path.find_last_of(L'.');
      if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash)) return L"";
      return Lower(path.substr(dot));
    }

    // npm이 설치한 서버는 확장자 없는 sh 스크립트, .cmd, .ps1이 같은 폴더에 같이 생겨요.
    // 확장자 없는 파일은 CreateProcess로 실행할 수 없으니, PATHEXT 확장자만 후보로 삼아요.
    std::wstring FindExecutable(std::wstring const& command, std::wstring const& cwd, EnvMap const& env)
    {
      std::vector<std::wstring> exts;
      auto pe = env.find(L"PATHEXT");
      exts = SplitList(pe != env.end() ? pe->second : L".COM;.EXE;.BAT;.CMD", L';');
      std::set<std::wstring> extSet;
      for (auto& e : exts) extSet.insert(Lower(e));

      auto tryBase = [&](std::wstring const& base) -> std::wstring {
        if (extSet.count(ExtOf(base))) {
          if (IsFile(base)) return base;
          return L"";
        }
        for (auto& e : exts) {
          if (IsFile(base + e)) return base + e;
        }
        return L"";
        };

      if (command.find_first_of(L"\\/:") != std::wstring::npos) {
        bool absolute = command.size() > 1 && (command[1] == L':' || command[0] == L'\\' || command[0] == L'/');
        std::wstring base = (absolute || cwd.empty()) ? command : (cwd + L"\\" + command);
        return tryBase(base);
      }
      auto pv = env.find(L"PATH");
      if (pv == env.end()) return L"";
      for (auto& dir : SplitList(pv->second, L';')) {
        std::wstring r = tryBase(dir + L"\\" + command);
        if (!r.empty()) return r;
      }
      return L"";
    }

    std::wstring QuoteArg(std::wstring const& a)
    {
      if (!a.empty() && a.find_first_of(L" \t\n\v\"") == std::wstring::npos) return a;
      std::wstring r = L"\"";
      for (auto it = a.begin();; ++it) {
        unsigned backslashes = 0;
        while (it != a.end() && *it == L'\\') { ++it; ++backslashes; }
        if (it == a.end()) { r.append(backslashes * 2, L'\\'); break; }
        if (*it == L'"') { r.append(backslashes * 2 + 1, L'\\'); r.push_back(L'"'); }
        else { r.append(backslashes, L'\\'); r.push_back(*it); }
      }
      r.push_back(L'"');
      return r;
    }

    bool MakePipe(winrt::handle& readEnd, winrt::handle& writeEnd, bool childReads)
    {
      SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
      if (!CreatePipe(readEnd.put(), writeEnd.put(), &sa, 0)) return false;
      SetHandleInformation(childReads ? writeEnd.get() : readEnd.get(), HANDLE_FLAG_INHERIT, 0); // 부모 쪽 끝은 상속 금지
      return true;
    }

    void Fail(winrt::Microsoft::ReactNative::ReactPromise<void>& p, char const* code, std::string const& msg)
    {
      winrt::Microsoft::ReactNative::ReactError e;
      e.Code = code;
      e.Message = msg;
      p.Reject(std::move(e));
    }

    // ───────── 프로세스 하나의 상태 ─────────
    struct Proc {
      int id = 0;
      winrt::handle process, job, stdinW, outR, errR;
      std::thread outThread, errThread, writerThread;
      std::atomic<bool> quiet{ false }; // 모듈이 사라진 뒤에는 이벤트를 보내지 않아요

      // stdin 쓰기 큐 (직렬 처리로 호출 순서 보장)
      std::mutex wm;
      std::condition_variable wcv;
      std::deque<std::function<void()>> wq;
      bool wstop = false;
      bool stdinClosed = false;

      std::mutex rm; // 리더 스레드 종료 집계
      std::condition_variable rcv;
      int readersDone = 0;

      std::mutex km; // kill 대기자
      bool exited = false;
      std::vector<std::function<void()>> killWaiters;

      bool Enqueue(std::function<void()> f) {
        std::lock_guard<std::mutex> lk(wm);
        if (wstop) return false;
        wq.push_back(std::move(f));
        wcv.notify_one();
        return true;
      }

      void Terminate() {
        if (job) TerminateJobObject(job.get(), 1); // 손자 프로세스까지 종료
        else if (process) TerminateProcess(process.get(), 1);
      }
    };

    using BytesEmit = std::function<void(ReactNativeStdioCodegen::StdioSpec_IdAndBytes)>;
    using ExitEmit = std::function<void(ReactNativeStdioCodegen::StdioSpec_IdAndCode)>;
    using ErrorEmit = std::function<void(ReactNativeStdioCodegen::StdioSpec_IdAndError)>;
  } // namespace

  // ───────── 모듈 상태 (모듈 수명에 묶임) ─────────
  struct ReactNativeStdio::State {
    std::mutex m;
    std::map<int, std::shared_ptr<Proc>> procs;

    std::shared_ptr<Proc> Find(int id) {
      std::lock_guard<std::mutex> lk(m);
      auto it = procs.find(id);
      return it == procs.end() ? nullptr : it->second;
    }

    ~State() { // JS 리로드/앱 종료 시 남은 서버 정리
      std::vector<std::shared_ptr<Proc>> all;
      {
        std::lock_guard<std::mutex> lk(m);
        for (auto& kv : procs) all.push_back(kv.second);
        procs.clear();
      }
      for (auto& p : all) {
        p->quiet = true;
        p->Terminate();
      }
    }
  };

  namespace
  {
    void ReadPump(std::shared_ptr<Proc> p, HANDLE h, BytesEmit emit, ErrorEmit emitError)
    {
      std::vector<uint8_t> buf(32 * 1024);
      for (;;) {
        DWORD n = 0;
        if (!ReadFile(h, buf.data(), (DWORD)buf.size(), &n, nullptr)) {
          DWORD e = GetLastError();
          if (e != ERROR_BROKEN_PIPE && e != ERROR_OPERATION_ABORTED && !p->quiet && emitError) {
            ReactNativeStdioCodegen::StdioSpec_IdAndError ev;
            ev.id = p->id;
            ev.message = LastErrorMessage(e);
            emitError(ev);
          }
          break;
        }
        if (n == 0) break;
        if (p->quiet) break;
        if (emit) {
          ReactNativeStdioCodegen::StdioSpec_IdAndBytes ev;
          ev.id = p->id;
          ev.bytes = B64Encode(buf.data(), n);
          emit(ev);
        }
      }
      {
        std::lock_guard<std::mutex> lk(p->rm);
        p->readersDone++;
      }
      p->rcv.notify_all();
    }

    void WriterPump(std::shared_ptr<Proc> p)
    {
      for (;;) {
        std::function<void()> task;
        {
          std::unique_lock<std::mutex> lk(p->wm);
          p->wcv.wait(lk, [&] { return !p->wq.empty() || p->wstop; });
          if (p->wq.empty()) break; // wstop && 비어 있음
          task = std::move(p->wq.front());
          p->wq.pop_front();
        }
        task();
      }
    }

    void WaitPump(std::shared_ptr<Proc> p, std::weak_ptr<ReactNativeStdio::State> weak, ExitEmit emitExit)
    {
      WaitForSingleObject(p->process.get(), INFINITE);
      DWORD code = 0;
      GetExitCodeProcess(p->process.get(), &code);

      // 남은 출력이 모두 전달될 때까지 기다려요. 손자 프로세스가 파이프를 쥐고 있으면 2초 후 강제로 끊어요.
      {
        std::unique_lock<std::mutex> lk(p->rm);
        p->rcv.wait_for(lk, std::chrono::seconds(2), [&] { return p->readersDone >= 2; });
        if (p->readersDone < 2) {
          CancelSynchronousIo(p->outThread.native_handle());
          CancelSynchronousIo(p->errThread.native_handle());
        }
      }
      if (p->outThread.joinable()) p->outThread.join();
      if (p->errThread.joinable()) p->errThread.join();

      { // 쓰기 스레드 정리 (남은 작업은 파이프가 끊겨 있어 즉시 실패해요)
        std::lock_guard<std::mutex> lk(p->wm);
        p->wstop = true;
      }
      p->wcv.notify_all();
      if (p->writerThread.joinable()) p->writerThread.join();
      p->stdinW.close();

      if (auto s = weak.lock()) {
        std::lock_guard<std::mutex> lk(s->m);
        s->procs.erase(p->id);
      }

      if (!p->quiet && emitExit) {
        ReactNativeStdioCodegen::StdioSpec_IdAndCode ev;
        ev.id = p->id;
        ev.code = (int)code; // 크래시는 0xC0000005 같은 값이 음수로 보여요
        emitExit(ev);
      }

      std::vector<std::function<void()>> waiters;
      {
        std::lock_guard<std::mutex> lk(p->km);
        p->exited = true;
        waiters.swap(p->killWaiters);
      }
      for (auto& w : waiters) w();
    }
  } // namespace

  // ───────── Spec 메서드 ─────────
  void ReactNativeStdio::Initialize(React::ReactContext const& reactContext) noexcept
  {
    m_context = reactContext;
    m_state = std::make_shared<State>();
  }

  void ReactNativeStdio::startProcess(
    double id, std::string command, std::vector<std::string> const& args,
    std::string cwd, std::string env, winrt::Microsoft::ReactNative::ReactPromise<void>&& result) noexcept
  {
    auto promise = std::make_shared<winrt::Microsoft::ReactNative::ReactPromise<void>>(std::move(result));
    try {
      int pid = (int)id;
      if (m_state->Find(pid)) { Fail(*promise, "E_DUPLICATE_ID", "process id already in use"); return; }

      // 1) 환경: 부모 환경에 병합
      EnvMap envMap = ParentEnv();
      MergeEnvJson(envMap, env);
      std::wstring wcwd = ToWide(cwd);

      // 2) 실행 파일 탐색
      std::wstring wcommand = ToWide(command);
      std::wstring exe = FindExecutable(wcommand, wcwd, envMap);
      if (exe.empty()) { Fail(*promise, "E_NOT_FOUND", "command not found: " + command); return; }

      // 3) 커맨드라인 구성 (.cmd/.bat는 cmd.exe 경유)
      std::wstring ext = ExtOf(exe);
      bool isBatch = (ext == L".cmd" || ext == L".bat");
      std::wstring appName, cmdline;
      if (isBatch) {
        // cmd.exe는 인자의 특수문자를 해석하므로, 위험한 문자가 있으면 거부해요 (명령 주입 방지)
        for (auto const& a : args) {
          if (a.find_first_of("\"%&|<>^\r\n") != std::string::npos) {
            Fail(*promise, "E_UNSAFE_ARGS", "arguments contain characters that are unsafe for .cmd/.bat launch");
            return;
          }
        }
        auto cs = envMap.find(L"ComSpec");
        if (cs != envMap.end()) appName = cs->second;
        else {
          wchar_t sys[MAX_PATH];
          UINT n = GetSystemDirectoryW(sys, MAX_PATH);
          appName = std::wstring(sys, n) + L"\\cmd.exe";
        }
        cmdline = L"\"" + appName + L"\" /d /s /c \"" + QuoteArg(exe);
        for (auto const& a : args) cmdline += L" " + QuoteArg(ToWide(a));
        cmdline += L"\"";
      }
      else {
        appName = exe;
        cmdline = QuoteArg(exe);
        for (auto const& a : args) cmdline += L" " + QuoteArg(ToWide(a));
      }

      // 4) 파이프
      winrt::handle inR, inW, outR, outW, errR, errW;
      if (!MakePipe(inR, inW, true) || !MakePipe(outR, outW, false) || !MakePipe(errR, errW, false)) {
        Fail(*promise, "E_LAUNCH_FAILED", "CreatePipe failed: " + LastErrorMessage(GetLastError()));
        return;
      }

      // 5) 잡 오브젝트: 에디터가 종료되면 서버도 함께 종료돼요
      winrt::handle job{ CreateJobObjectW(nullptr, nullptr) };
      if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &info, sizeof(info));
      }

      // 6) 지정한 3개 핸들만 상속
      SIZE_T attrSize = 0;
      InitializeProcThreadAttributeList(nullptr, 1, 0, &attrSize);
      std::vector<BYTE> attrBuf(attrSize);
      auto attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrBuf.data());
      if (!InitializeProcThreadAttributeList(attrs, 1, 0, &attrSize)) {
        Fail(*promise, "E_LAUNCH_FAILED", LastErrorMessage(GetLastError()));
        return;
      }
      HANDLE inherit[3] = { inR.get(), outW.get(), errW.get() };
      UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, sizeof(inherit), nullptr, nullptr);

      STARTUPINFOEXW si{};
      si.StartupInfo.cb = sizeof(si);
      si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
      si.StartupInfo.hStdInput = inR.get();
      si.StartupInfo.hStdOutput = outW.get();
      si.StartupInfo.hStdError = errW.get();
      si.lpAttributeList = attrs;

      std::wstring envBlock = BuildEnvBlock(envMap);
      PROCESS_INFORMATION pi{};
      BOOL ok = CreateProcessW(
        appName.c_str(), cmdline.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT,
        envBlock.data(), wcwd.empty() ? nullptr : wcwd.c_str(), &si.StartupInfo, &pi);
      DWORD launchErr = ok ? 0 : GetLastError();
      DeleteProcThreadAttributeList(attrs);
      if (!ok) { Fail(*promise, "E_LAUNCH_FAILED", LastErrorMessage(launchErr)); return; }

      auto p = std::make_shared<Proc>();
      p->id = pid;
      p->process.attach(pi.hProcess);

      // 자식 쪽 파이프 끝은 부모에서 닫아야 EOF/브로큰 파이프가 제대로 전달돼요
      inR.close(); outW.close(); errW.close();

      if (job && !AssignProcessToJobObject(job.get(), p->process.get())) job.close(); // 실패 시 TerminateProcess로 대체
      p->job = std::move(job);

      if (ResumeThread(pi.hThread) == (DWORD)-1) {
        DWORD e = GetLastError();
        CloseHandle(pi.hThread);
        p->Terminate();
        Fail(*promise, "E_LAUNCH_FAILED", LastErrorMessage(e));
        return;
      }
      CloseHandle(pi.hThread);

      p->stdinW = std::move(inW);
      p->outR = std::move(outR);
      p->errR = std::move(errR);

      // 7) 등록 후 스레드 시작
      {
        std::lock_guard<std::mutex> lk(m_state->m);
        m_state->procs[pid] = p;
      }
      BytesEmit emitOut = onStdout, emitErr = onStderr; // 콜백은 복사해서 쓰고, this는 캡처하지 않아요
      ExitEmit emitExit = onExit;
      ErrorEmit emitError = onError;

      p->outThread = std::thread(ReadPump, p, p->outR.get(), emitOut, emitError);
      p->errThread = std::thread(ReadPump, p, p->errR.get(), emitErr, emitError);
      p->writerThread = std::thread(WriterPump, p);
      std::thread(WaitPump, p, std::weak_ptr<State>(m_state), emitExit).detach();

      promise->Resolve();
    }
    catch (std::exception const& e) {
      Fail(*promise, "E_LAUNCH_FAILED", e.what());
    }
    catch (...) {
      Fail(*promise, "E_LAUNCH_FAILED", "unknown error");
    }
  }

  void ReactNativeStdio::writeStdin(double id, std::string bytes, winrt::Microsoft::ReactNative::ReactPromise<void>&& result) noexcept
  {
    auto promise = std::make_shared<winrt::Microsoft::ReactNative::ReactPromise<void>>(std::move(result));
    auto p = m_state->Find((int)id);
    if (!p) { Fail(*promise, "E_NO_PROCESS", "no such process"); return; }

    bool queued = p->Enqueue([p, promise, bytes = std::move(bytes)]() {
      if (p->stdinClosed || !p->stdinW) { Fail(*promise, "E_STDIN_CLOSED", "stdin already closed"); return; }
      std::vector<uint8_t> data;
      if (!B64Decode(bytes, data)) { Fail(*promise, "E_BAD_BASE64", "invalid base64"); return; }
      size_t off = 0;
      while (off < data.size()) {
        DWORD w = 0;
        if (!WriteFile(p->stdinW.get(), data.data() + off, (DWORD)(data.size() - off), &w, nullptr)) {
          Fail(*promise, "E_WRITE_FAILED", LastErrorMessage(GetLastError()));
          return;
        }
        off += w;
      }
      promise->Resolve();
      });
    if (!queued) Fail(*promise, "E_NO_PROCESS", "process exited");
  }

  void ReactNativeStdio::closeStdin(double id, winrt::Microsoft::ReactNative::ReactPromise<void>&& result) noexcept
  {
    auto promise = std::make_shared<winrt::Microsoft::ReactNative::ReactPromise<void>>(std::move(result));
    auto p = m_state->Find((int)id);
    if (!p) { promise->Resolve(); return; }

    bool queued = p->Enqueue([p, promise]() { // 앞선 쓰기가 끝난 뒤에 닫아요
      if (!p->stdinClosed) {
        p->stdinClosed = true;
        p->stdinW.close();
      }
      promise->Resolve();
      });
    if (!queued) promise->Resolve();
  }

  void ReactNativeStdio::killProcess(double id, winrt::Microsoft::ReactNative::ReactPromise<void>&& result) noexcept
  {
    auto promise = std::make_shared<winrt::Microsoft::ReactNative::ReactPromise<void>>(std::move(result));
    auto p = m_state->Find((int)id);
    if (!p) { promise->Resolve(); return; }
    {
      std::lock_guard<std::mutex> lk(p->km);
      if (p->exited) { promise->Resolve(); return; }
      p->killWaiters.push_back([promise]() { promise->Resolve(); }); // 실제 종료 후 resolve
    }
    p->Terminate();
  }

} // namespace winrt::ReactNativeStdio