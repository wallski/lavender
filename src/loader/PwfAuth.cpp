#include "pch.h"
#include "loader/PwfAuth.h"

#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <cstdlib>
#include <cstring>
#include <ctime>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")

namespace PwfAuth {

namespace {

    const char* kBaseUrl = "https://pwfauth.com";
    const char* kBackupUrl = "https://pwfauth.net";

    const char* kAppSecret =
        "bdf00338b080ac4fd3f151266111721c"
        "01ce20387094d019dedb36ea8d533909";

    std::string& ActiveBase() {
        static std::string base = kBaseUrl;
        return base;
    }

    struct JVal {
        enum Type { TNull, TBool, TNum, TStr, TArr, TObj } type = TNull;
        bool b = false;
        double n = 0;
        std::string s;
        std::vector<JVal> arr;
        std::vector<std::pair<std::string, JVal>> obj;

        const JVal* Find(const std::string& k) const {
            for (const auto& kv : obj) if (kv.first == k) return &kv.second;
            return nullptr;
        }
        std::string Str() const { return type == TStr ? s : std::string(); }
        bool Bool() const { return type == TBool && b; }
        int Int() const { return type == TNum ? (int)n : 0; }
    };

    inline bool JBool(const JVal& v, const char* key, bool d = false) {
        const JVal* p = v.Find(key);
        return p ? p->Bool() : d;
    }

    inline std::string JStr(const JVal& v, const char* key, const std::string& d = "") {
        const JVal* p = v.Find(key);
        return p ? p->Str() : d;
    }

    inline int JInt(const JVal& v, const char* key, int d = 0) {
        const JVal* p = v.Find(key);
        return p ? p->Int() : d;
    }

    class Json {
    public:
        explicit Json(const std::string& t) : m_t(t), m_i(0) {}

        bool Parse(JVal& v) { Skip(); return Value(v); }

    private:
        const std::string& m_t;
        size_t m_i;

        void Skip() {
            while (m_i < m_t.size() &&
                (m_t[m_i] == ' ' || m_t[m_i] == '\t' || m_t[m_i] == '\n' || m_t[m_i] == '\r'))
                m_i++;
        }

        bool Value(JVal& v) {
            Skip();
            if (m_i >= m_t.size()) return false;
            const char c = m_t[m_i];
            if (c == '{') return Object(v);
            if (c == '[') return Array(v);
            if (c == '"') { v.type = JVal::TStr; return String(v.s); }
            if (c == 't') { if (m_t.compare(m_i, 4, "true") == 0) { m_i += 4; v.type = JVal::TBool; v.b = true; return true; } return false; }
            if (c == 'f') { if (m_t.compare(m_i, 5, "false") == 0) { m_i += 5; v.type = JVal::TBool; v.b = false; return true; } return false; }
            if (c == 'n') { if (m_t.compare(m_i, 4, "null") == 0) { m_i += 4; v.type = JVal::TNull; return true; } return false; }
            return Number(v);
        }

        bool Object(JVal& v) {
            v.type = JVal::TObj;
            m_i++;
            Skip();
            if (m_i < m_t.size() && m_t[m_i] == '}') { m_i++; return true; }
            for (;;) {
                Skip();
                std::string key;
                if (!String(key)) return false;
                Skip();
                if (m_i >= m_t.size() || m_t[m_i] != ':') return false;
                m_i++;
                JVal val;
                if (!Value(val)) return false;
                v.obj.emplace_back(std::move(key), std::move(val));
                Skip();
                if (m_i >= m_t.size()) return false;
                if (m_t[m_i] == ',') { m_i++; continue; }
                if (m_t[m_i] == '}') { m_i++; break; }
                return false;
            }
            return true;
        }

        bool Array(JVal& v) {
            v.type = JVal::TArr;
            m_i++;
            Skip();
            if (m_i < m_t.size() && m_t[m_i] == ']') { m_i++; return true; }
            for (;;) {
                JVal val;
                if (!Value(val)) return false;
                v.arr.push_back(std::move(val));
                Skip();
                if (m_i >= m_t.size()) return false;
                if (m_t[m_i] == ',') { m_i++; continue; }
                if (m_t[m_i] == ']') { m_i++; break; }
                return false;
            }
            return true;
        }

        bool String(std::string& out) {
            Skip();
            if (m_i >= m_t.size() || m_t[m_i] != '"') return false;
            m_i++;
            out.clear();
            while (m_i < m_t.size()) {
                char c = m_t[m_i++];
                if (c == '"') return true;
                if (c != '\\') { out.push_back(c); continue; }
                if (m_i >= m_t.size()) return false;
                const char e = m_t[m_i++];
                switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    if (m_i + 4 > m_t.size()) return false;
                    unsigned code = 0;
                    for (int k = 0; k < 4; ++k) {
                        const char h = m_t[m_i++];
                        code <<= 4;
                        if (h >= '0' && h <= '9') code |= (unsigned)(h - '0');
                        else if (h >= 'a' && h <= 'f') code |= (unsigned)(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') code |= (unsigned)(h - 'A' + 10);
                        else return false;
                    }
                    if (code < 0x80) out.push_back((char)code);
                    else if (code < 0x800) {
                        out.push_back((char)(0xC0 | (code >> 6)));
                        out.push_back((char)(0x80 | (code & 0x3F)));
                    } else {
                        out.push_back((char)(0xE0 | (code >> 12)));
                        out.push_back((char)(0x80 | ((code >> 6) & 0x3F)));
                        out.push_back((char)(0x80 | (code & 0x3F)));
                    }
                    break;
                }
                default: return false;
                }
            }
            return false;
        }

        bool Number(JVal& v) {
            const size_t start = m_i;
            while (m_i < m_t.size()) {
                const char c = m_t[m_i];
                if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E') m_i++;
                else break;
            }
            if (m_i == start) return false;
            v.type = JVal::TNum;
            v.n = atof(m_t.substr(start, m_i - start).c_str());
            return true;
        }
    };

    std::string JsonEscape(const std::string& in) {
        std::string out;
        out.reserve(in.size() + 8);
        for (char c : in) {
            switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if ((unsigned char)c < 0x20) { char b[8]; sprintf_s(b, "\\u%04x", (unsigned char)c); out += b; }
                else out.push_back(c);
            }
        }
        return out;
    }

    std::string B64Encode(const std::vector<uint8_t>& data) {
        static const char* tbl =
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;
        int val = 0, bits = -6;
        for (uint8_t c : data) {
            val = (val << 8) + c; bits += 8;
            while (bits >= 0) { out.push_back(tbl[(val >> bits) & 0x3F]); bits -= 6; }
        }
        if (bits > -6) out.push_back(tbl[((val << 8) >> (bits + 8)) & 0x3F]);
        while (out.size() % 4) out.push_back('=');
        return out;
    }

    std::vector<uint8_t> B64Decode(const std::string& in) {
        static const char* tbl =
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::vector<int> T(256, -1);
        for (int i = 0; i < 64; ++i) T[(unsigned char)tbl[i]] = i;
        std::vector<uint8_t> out;
        int val = 0, bits = -8;
        for (unsigned char c : in) {
            if (T[c] == -1) break;
            val = (val << 6) + T[c]; bits += 6;
            if (bits >= 0) { out.push_back((uint8_t)((val >> bits) & 0xFF)); bits -= 8; }
        }
        return out;
    }

    std::vector<uint8_t> Sha256(const std::string& data) {
        std::vector<uint8_t> out(32, 0);
        BCRYPT_ALG_HANDLE alg = nullptr;
        if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0)
            return out;
        BCRYPT_HASH_HANDLE hash = nullptr;
        BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0);
        BCryptHashData(hash, (PUCHAR)data.data(), (ULONG)data.size(), 0);
        BCryptFinishHash(hash, out.data(), 32, 0);
        BCryptDestroyHash(hash);
        BCryptCloseAlgorithmProvider(alg, 0);
        return out;
    }

    std::string HmacHex(const std::vector<uint8_t>& key, const std::string& msg) {
        std::vector<uint8_t> digest(32, 0);
        BCRYPT_ALG_HANDLE alg = nullptr;
        if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr,
                BCRYPT_ALG_HANDLE_HMAC_FLAG) != 0)
            return "";
        BCRYPT_HASH_HANDLE hash = nullptr;
        BCryptCreateHash(alg, &hash, nullptr, 0, (PUCHAR)key.data(), (ULONG)key.size(), 0);
        BCryptHashData(hash, (PUCHAR)msg.data(), (ULONG)msg.size(), 0);
        BCryptFinishHash(hash, digest.data(), 32, 0);
        BCryptDestroyHash(hash);
        BCryptCloseAlgorithmProvider(alg, 0);

        static const char* hex = "0123456789abcdef";
        std::string out;
        out.reserve(64);
        for (uint8_t b : digest) { out.push_back(hex[b >> 4]); out.push_back(hex[b & 0xF]); }
        return out;
    }

    bool ConstantTimeEqual(const std::string& a, const std::string& b) {
        if (a.size() != b.size()) return false;
        unsigned char diff = 0;
        for (size_t i = 0; i < a.size(); ++i) diff |= (unsigned char)(a[i] ^ b[i]);
        return diff == 0;
    }

    void RandomBytes(std::vector<uint8_t>& out, size_t n) {
        out.resize(n);
        BCryptGenRandom(nullptr, out.data(), (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    }

    bool AesCbc(const std::vector<uint8_t>& key, const std::vector<uint8_t>& iv,
        const std::vector<uint8_t>& in, bool encrypt, std::vector<uint8_t>& out) {
        BCRYPT_ALG_HANDLE alg = nullptr;
        if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0) != 0) return false;
        BCryptSetProperty(alg, BCRYPT_CHAINING_MODE,
            (PUCHAR)BCRYPT_CHAIN_MODE_CBC, sizeof(BCRYPT_CHAIN_MODE_CBC), 0);

        BCRYPT_KEY_HANDLE hkey = nullptr;
        if (BCryptGenerateSymmetricKey(alg, &hkey, nullptr, 0,
                (PUCHAR)key.data(), (ULONG)key.size(), 0) != 0) {
            BCryptCloseAlgorithmProvider(alg, 0);
            return false;
        }

        std::vector<uint8_t> ivCopy = iv;
        ULONG outLen = 0;
        NTSTATUS st;
        if (encrypt)
            st = BCryptEncrypt(hkey, (PUCHAR)in.data(), (ULONG)in.size(), nullptr,
                ivCopy.data(), (ULONG)ivCopy.size(), nullptr, 0, &outLen, BCRYPT_BLOCK_PADDING);
        else
            st = BCryptDecrypt(hkey, (PUCHAR)in.data(), (ULONG)in.size(), nullptr,
                ivCopy.data(), (ULONG)ivCopy.size(), nullptr, 0, &outLen, BCRYPT_BLOCK_PADDING);
        if (st != 0) { BCryptDestroyKey(hkey); BCryptCloseAlgorithmProvider(alg, 0); return false; }

        out.resize(outLen);
        if (encrypt)
            st = BCryptEncrypt(hkey, (PUCHAR)in.data(), (ULONG)in.size(), nullptr,
                ivCopy.data(), (ULONG)ivCopy.size(), out.data(), outLen, &outLen, BCRYPT_BLOCK_PADDING);
        else
            st = BCryptDecrypt(hkey, (PUCHAR)in.data(), (ULONG)in.size(), nullptr,
                ivCopy.data(), (ULONG)ivCopy.size(), out.data(), outLen, &outLen, BCRYPT_BLOCK_PADDING);

        out.resize(st == 0 ? outLen : 0);
        BCryptDestroyKey(hkey);
        BCryptCloseAlgorithmProvider(alg, 0);
        return st == 0;
    }

    struct Envelope {
        std::vector<uint8_t> encKey, macKey;

        Envelope() {
            encKey = Sha256(std::string("enc:") + kAppSecret);
            macKey = Sha256(std::string("mac:") + kAppSecret);
        }

        std::string Encrypt(const std::string& plain) const {
            std::vector<uint8_t> iv;
            RandomBytes(iv, 16);

            std::vector<uint8_t> ct;
            AesCbc(encKey, iv, std::vector<uint8_t>(plain.begin(), plain.end()), true, ct);

            std::vector<uint8_t> combined = iv;
            combined.insert(combined.end(), ct.begin(), ct.end());

            const std::string p = B64Encode(combined);
            const long t = (long)time(nullptr);
            const std::string s = HmacHex(macKey, p + std::to_string(t));

            return std::string("{\"p\":\"") + p + "\",\"t\":" + std::to_string(t) +
                ",\"s\":\"" + s + "\"}";
        }

        bool Decrypt(const std::string& envJson, std::string& plainOut, std::string& err) const {
            JVal env;
            if (!Json(envJson).Parse(env) || !env.Find("p") || !env.Find("t") || !env.Find("s")) {
                err = "Invalid envelope format";
                return false;
            }
            const std::string p = JStr(env, "p");
            const long t = (long)JInt(env, "t");
            const std::string s = JStr(env, "s");

            if (!ConstantTimeEqual(HmacHex(macKey, p + std::to_string(t)), s)) {
                err = "Signature verification failed";
                return false;
            }
            if (std::abs((long)time(nullptr) - t) > 300) {
                err = "Request expired - check your system clock";
                return false;
            }

            const std::vector<uint8_t> combined = B64Decode(p);
            if (combined.size() <= 16) { err = "Malformed ciphertext"; return false; }

            std::vector<uint8_t> iv(combined.begin(), combined.begin() + 16);
            std::vector<uint8_t> ct(combined.begin() + 16, combined.end());
            std::vector<uint8_t> plain;
            if (!AesCbc(encKey, iv, ct, false, plain)) {
                err = "Decryption failed (bad key or corrupted payload)";
                return false;
            }
            plainOut.assign(plain.begin(), plain.end());
            return true;
        }
    };

    Envelope& Env() {
        static Envelope e;
        return e;
    }

    std::wstring Widen(const std::string& s) {
        if (s.empty()) return L"";
        const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
        std::wstring w((size_t)n, 0);
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), n);
        return w;
    }

    bool SplitUrl(const std::string& url, std::wstring& host, std::wstring& path, bool& secure) {
        std::string u = url;
        secure = false;
        if (u.rfind("https://", 0) == 0) { secure = true; u = u.substr(8); }
        else if (u.rfind("http://", 0) == 0) { u = u.substr(7); }

        const size_t slash = u.find('/');
        const std::string h = (slash == std::string::npos) ? u : u.substr(0, slash);
        const std::string p = (slash == std::string::npos) ? "/" : u.substr(slash);
        host = Widen(h);
        path = Widen(p);
        return !h.empty();
    }

    bool HttpRequest(const std::string& url, const std::string& body,
        std::string& outBody, long& outStatus, std::string& err) {
        std::wstring host, wpath;
        bool secure = false;
        if (!SplitUrl(url, host, wpath, secure)) { err = "Bad server URL"; return false; }

        HINTERNET ses = WinHttpOpen(L"LavenderLoader/1.0",
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!ses) { err = "WinHttpOpen failed"; return false; }
        WinHttpSetTimeouts(ses, 15000, 15000, 15000, 15000);

        const INTERNET_PORT port = secure ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT;
        HINTERNET con = WinHttpConnect(ses, host.c_str(), port, 0);
        if (!con) { err = "Cannot reach the license server"; WinHttpCloseHandle(ses); return false; }

        const DWORD flags = secure ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET req = WinHttpOpenRequest(con, L"POST", wpath.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (!req) {
            err = "WinHttpOpenRequest failed";
            WinHttpCloseHandle(con); WinHttpCloseHandle(ses);
            return false;
        }

        const std::wstring headers = L"Content-Type: application/json\r\nX-App-Secret: " +
            Widen(kAppSecret) + L"\r\n";

        const BOOL sent = WinHttpSendRequest(req, headers.c_str(), (DWORD)-1L,
            body.empty() ? (LPVOID)WINHTTP_NO_REQUEST_DATA : (LPVOID)body.data(),
            (DWORD)body.size(), (DWORD)body.size(), 0);
        if (!sent) {
            err = "Request failed (" + std::to_string(GetLastError()) + ")";
            WinHttpCloseHandle(req); WinHttpCloseHandle(con); WinHttpCloseHandle(ses);
            return false;
        }

        if (!WinHttpReceiveResponse(req, nullptr)) {
            err = "No reply from the license server (" + std::to_string(GetLastError()) + ")";
            WinHttpCloseHandle(req); WinHttpCloseHandle(con); WinHttpCloseHandle(ses);
            return false;
        }

        DWORD status = 0, slen = sizeof(status);
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &slen, WINHTTP_NO_HEADER_INDEX);
        outStatus = (long)status;

        std::string resp;
        for (;;) {
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(req, &avail) || avail == 0) break;
            std::string chunk;
            chunk.resize(avail);
            DWORD read = 0;
            if (!WinHttpReadData(req, chunk.data(), avail, &read) || read == 0) break;
            resp.append(chunk.data(), read);
        }
        outBody = std::move(resp);

        WinHttpCloseHandle(req);
        WinHttpCloseHandle(con);
        WinHttpCloseHandle(ses);
        return true;
    }

    bool IsEnvelope(const JVal& v) {
        return v.type == JVal::TObj && v.Find("p") && v.Find("t") && v.Find("s");
    }

    bool ParseReply(const std::string& raw, long status, JVal& out, std::string& err) {
        if (raw.find_first_not_of(" \t\r\n") == std::string::npos) {
            err = "License server returned HTTP " + std::to_string(status) + " with an empty body";
            return false;
        }
        JVal probe;
        if (!Json(raw).Parse(probe)) {
            err = "License server returned HTTP " + std::to_string(status) + " (non-JSON body)";
            return false;
        }
        if (IsEnvelope(probe)) {
            std::string plain;
            if (!Env().Decrypt(raw, plain, err)) return false;
            if (!Json(plain).Parse(out)) { err = "Malformed decrypted payload"; return false; }
            return true;
        }
        if (status >= 400 && !probe.Find("success")) {
            err = "License server returned HTTP " + std::to_string(status);
            return false;
        }
        out = probe;
        return true;
    }

    bool Post(const std::string& path, const std::string& body, bool enveloped,
        JVal& out, std::string& err) {
        const std::string payload = enveloped ? Env().Encrypt(body) : body;

        std::string raw;
        long status = 0;
        std::string firstErr;

        const bool got = HttpRequest(ActiveBase() + path, payload, raw, status, firstErr);
        if (got) return ParseReply(raw, status, out, err);

        if (ActiveBase() != kBackupUrl) {
            std::string backupErr;
            if (HttpRequest(std::string(kBackupUrl) + path, payload, raw, status, backupErr)) {
                ActiveBase() = kBackupUrl;
                return ParseReply(raw, status, out, err);
            }
            err = backupErr;
            return false;
        }

        err = firstErr;
        return false;
    }

    bool IsKillCode(const std::string& code) {
        static const char* codes[] = {
            "BANNED", "PAUSED", "EXPIRED", "HWID_RESET", "MAINTENANCE",
            "SESSION_REVOKED", "SESSION_EXPIRED", "SESSION_MISMATCH"
        };
        for (const char* c : codes) if (code == c) return true;
        return false;
    }

    std::string ReadMachineGuid() {
        char buf[128] = { 0 };
        DWORD size = sizeof(buf);
        HKEY key = nullptr;
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", 0,
                KEY_READ | KEY_WOW64_64KEY, &key) == ERROR_SUCCESS) {
            RegQueryValueExA(key, "MachineGuid", nullptr, nullptr, (LPBYTE)buf, &size);
            RegCloseKey(key);
        }
        return std::string(buf);
    }

}

std::string HardwareId() {
    static std::string cached;
    if (!cached.empty()) return cached;

    std::string seed = ReadMachineGuid();
    DWORD serial = 0;
    GetVolumeInformationA("C:\\", nullptr, 0, &serial, nullptr, nullptr, nullptr, 0);
    char sbuf[32];
    sprintf_s(sbuf, "|%08X", serial);
    seed += sbuf;

    const std::vector<uint8_t> h = Sha256(seed);
    static const char* hex = "0123456789abcdef";
    std::string out;
    out.reserve(32);
    for (int i = 0; i < 16; ++i) { out.push_back(hex[h[i] >> 4]); out.push_back(hex[h[i] & 0xF]); }

    cached = out;
    return cached;
}

LoginResult Login(const std::string& licenseKey) {
    LoginResult r;
    r.licenseKey = licenseKey;

    const std::string body =
        "{\"license_key\":\"" + JsonEscape(licenseKey) + "\",\"hwid\":\"" + JsonEscape(HardwareId()) + "\"}";

    JVal out;
    std::string err;
    if (!Post("/api/auth/login.php", body, true, out, err)) {
        r.error = err.empty() ? "Could not reach the license server" : err;
        return r;
    }

    if (JBool(out, "success")) {
        r.ok = true;
        r.sessionId = JStr(out, "session_id");
        r.heartbeatInterval = JInt(out, "heartbeat_interval", 30);
        if (r.heartbeatInterval <= 0) r.heartbeatInterval = 30;
    } else {
        r.error = JStr(out, "message");
        if (r.error.empty()) r.error = JStr(out, "error_code");
        if (r.error.empty()) r.error = "That license key was rejected";
    }
    return r;
}

HeartbeatResult Heartbeat(const std::string& sessionId, const std::string& licenseKey) {
    HeartbeatResult r;
    if (sessionId.empty()) { r.revoked = true; r.code = "SESSION_EXPIRED"; return r; }

    const std::string body =
        "{\"session_id\":\"" + JsonEscape(sessionId) + "\",\"license_key\":\"" + JsonEscape(licenseKey) + "\"}";

    JVal out;
    std::string err;
    if (!Post("/api/auth/heartbeat.php", body, true, out, err)) {
        r.message = err;
        return r;
    }

    if (JBool(out, "success")) { r.ok = true; return r; }

    const std::string code = JStr(out, "error_code");
    if (IsKillCode(code)) {
        r.revoked = true;
        r.code = code;
        r.message = JStr(out, "message");
    } else {
        r.ok = true;
    }
    return r;
}

void Logout(const std::string& sessionId, const std::string& licenseKey) {
    if (sessionId.empty()) return;
    const std::string body =
        "{\"session_id\":\"" + JsonEscape(sessionId) + "\",\"license_key\":\"" + JsonEscape(licenseKey) + "\"}";
    JVal out;
    std::string err;
    Post("/api/auth/logout.php", body, true, out, err);
}

}
