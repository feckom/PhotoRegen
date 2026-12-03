#include "model_manifest.h"
#include <windows.h>
#include <fstream>
#include <sstream>

static std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len);
    return out;
}

static std::string ExtractJsonString(const std::string& obj, const std::string& key) {
    std::string pat = "\"" + key + "\"";
    size_t pos = obj.find(pat);
    if (pos == std::string::npos) return "";
    pos = obj.find(':', pos + pat.size());
    if (pos == std::string::npos) return "";
    size_t q1 = obj.find('"', pos + 1);
    if (q1 == std::string::npos) return "";
    size_t q2 = obj.find('"', q1 + 1);
    if (q2 == std::string::npos) return "";
    return obj.substr(q1 + 1, q2 - q1 - 1);
}

static double ExtractJsonNumber(const std::string& obj, const std::string& key, double defVal) {
    std::string pat = "\"" + key + "\"";
    size_t pos = obj.find(pat);
    if (pos == std::string::npos) return defVal;
    pos = obj.find(':', pos + pat.size());
    if (pos == std::string::npos) return defVal;
    size_t start = obj.find_first_of("-0123456789.", pos + 1);
    if (start == std::string::npos) return defVal;
    return std::strtod(obj.c_str() + start, nullptr);
}

static bool ExtractJsonBool(const std::string& obj, const std::string& key, bool defVal) {
    std::string pat = "\"" + key + "\"";
    size_t pos = obj.find(pat);
    if (pos == std::string::npos) return defVal;
    pos = obj.find(':', pos + pat.size());
    if (pos == std::string::npos) return defVal;
    size_t tPos = obj.find("true", pos);
    size_t fPos = obj.find("false", pos);
    if (tPos != std::string::npos && (fPos == std::string::npos || tPos < fPos)) return true;
    if (fPos != std::string::npos) return false;
    return defVal;
}

static bool FileExistsW(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
}

// Reads "<prefix>_filename" / "<prefix>_url" pair from a manifest object.
static ModelAsset ReadAsset(const std::string& obj, const std::string& prefix) {
    ModelAsset a;
    a.filename = Utf8ToWide(ExtractJsonString(obj, prefix + "_filename"));
    a.url = Utf8ToWide(ExtractJsonString(obj, prefix + "_url"));
    return a;
}

bool ModelFilesPresent(const ModelEntry& m, const std::wstring& modelsDir) {
    for (const ModelAsset& a : m.AllAssets()) {
        if (!FileExistsW(modelsDir + L"\\" + a.filename)) return false;
    }
    return true;
}

std::vector<ModelEntry> LoadModelManifest(const std::wstring& manifestPath, const std::wstring& modelsDir) {
    std::vector<ModelEntry> entries;
    std::ifstream ifs(manifestPath.c_str(), std::ios::binary);
    if (!ifs.is_open()) return entries;

    std::ostringstream ss;
    ss << ifs.rdbuf();
    std::string json = ss.str();

    size_t pos = json.find("\"models\"");
    if (pos == std::string::npos) return entries;
    pos = json.find('[', pos);
    if (pos == std::string::npos) return entries;

    while (true) {
        size_t objStart = json.find('{', pos);
        if (objStart == std::string::npos) break;
        size_t objEnd = json.find('}', objStart);
        if (objEnd == std::string::npos) break;

        std::string obj = json.substr(objStart, objEnd - objStart + 1);
        ModelEntry e;
        e.id = Utf8ToWide(ExtractJsonString(obj, "id"));
        e.name = Utf8ToWide(ExtractJsonString(obj, "name"));
        e.main.filename = Utf8ToWide(ExtractJsonString(obj, "filename"));
        e.main.url = Utf8ToWide(ExtractJsonString(obj, "url"));
        e.filename = e.main.filename;
        e.supportsControlNet = ExtractJsonBool(obj, "supports_controlnet", false);
        e.defaultSteps = static_cast<int>(ExtractJsonNumber(obj, "default_steps", 20.0));
        e.defaultCfg = ExtractJsonNumber(obj, "default_cfg", 1.0);
        e.defaultDenoise = ExtractJsonNumber(obj, "default_denoise", 0.75);
        e.vae = ReadAsset(obj, "vae");
        e.clipL = ReadAsset(obj, "clip_l");
        e.t5xxl = ReadAsset(obj, "t5xxl");
        e.llm = ReadAsset(obj, "llm");
        e.isDownloaded = ModelFilesPresent(e, modelsDir);

        if (!e.name.empty() && !e.filename.empty()) {
            entries.push_back(e);
        }
        pos = objEnd + 1;
    }
    return entries;
}
