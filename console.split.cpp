// split.cpp - one console tool: split a file into parts, or merge the parts back.
//
// Usage: split <mode> <file> [key1] [key2] [size_mb] [out]
//
// Build (MSVC):  cl /EHsc /std:c++17 split.cpp
// Build (g++):   g++ -std=c++17 -O2 split.cpp -o split

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using Bytes = std::vector<unsigned char>;
inline Bytes DefaultHead() { return { 0x7A }; }
inline Bytes DefaultTail() { return { 0xA7, 0x4E }; }

inline std::string Trim(const std::string& s)
{
    const char* ws = " \t\r\n\"";
    size_t b = s.find_first_not_of(ws);
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(ws);
    return s.substr(b, e - b + 1);
}


inline std::string Ask(const std::string& prompt, const std::string& def = "")
{
    std::cout << prompt;
    if (!def.empty()) std::cout << " [" << def << "]";
    std::cout << ": " << std::flush;

    std::string line;
    std::getline(std::cin, line);
    line = Trim(line);
    return line.empty() ? def : line;
}


inline std::string Str(const fs::path& p)
{
    try { return p.string(); }
    catch (...) { return "<path>"; }
}


inline bool LoadBytes(const fs::path& p, Bytes& out, std::string& err)
{
    out.clear();

    std::error_code ec;
    auto size = fs::file_size(p, ec);
    if (ec) {
        err = "Cannot open file: " + Str(p);
        return false;
    }
    if (size == 0 || size > 1024 * 1024) {
        err = "Head/tail file must be between 1 byte and 1 MB: " + Str(p);
        return false;
    }

    std::ifstream f(p, std::ios::binary);
    if (!f) {
        err = "Cannot open file: " + Str(p);
        return false;
    }

    out.resize((size_t)size);
    f.read(reinterpret_cast<char*>(out.data()), (std::streamsize)size);
    if (!f) {
        out.clear();
        err = "Read error: " + Str(p);
        return false;
    }
    return true;
}


inline bool GetMarkers(const std::string& headFile, const std::string& tailFile,
    Bytes& head, Bytes& tail, std::string& err)
{
    if (headFile.empty()) head = DefaultHead();
    else if (!LoadBytes(fs::path(headFile), head, err)) return false;

    if (tailFile.empty()) tail = DefaultTail();
    else if (!LoadBytes(fs::path(tailFile), tail, err)) return false;

    return true;
}

inline fs::path ResolveOut(const fs::path& src, const std::string& name, const fs::path& fallback)
{
    if (name.empty()) return fallback;
    fs::path n(name);
    if (n.has_parent_path()) return n;
    return src.parent_path() / n;
}

// If p is ".../xxx-N.path", set base = ".../xxx" and return true
static bool BaseFromPart(const fs::path& p, fs::path& base)
{
    if (p.extension() != fs::path(".path")) return false;

    using C = fs::path::value_type;
    fs::path stem = p.stem();
    const auto& s = stem.native();

    size_t dash = s.rfind(static_cast<C>('-'));
    if (dash == std::basic_string<C>::npos || dash + 1 >= s.size()) return false;

    for (size_t k = dash + 1; k < s.size(); ++k)
        if (s[k] < static_cast<C>('0') || s[k] > static_cast<C>('9')) return false;

    base = p.parent_path() / fs::path(s.substr(0, dash));
    return true;
}

static bool DoSplit(const fs::path& src, const fs::path& outBase,
    unsigned long long chunkBytes,
    const Bytes& head, const Bytes& tail,
    int& parts, std::string& err)
{
    std::ifstream in(src, std::ios::binary);
    if (!in) {
        err = "Cannot open source file: " + Str(src);
        return false;
    }

    Bytes buf(1024 * 1024);
    parts = 0;

    while (in.peek() != std::char_traits<char>::eof())
    {
        ++parts;
        fs::path partPath = outBase;
        partPath += "-" + std::to_string(parts) + ".path";

        std::ofstream out(partPath, std::ios::binary | std::ios::trunc);
        if (!out) {
            err = "Cannot create file: " + Str(partPath);
            return false;
        }

        out.write(reinterpret_cast<const char*>(head.data()), (std::streamsize)head.size());

        unsigned long long remain = chunkBytes;
        while (remain > 0)
        {
            size_t want = remain < buf.size() ? (size_t)remain : buf.size();
            in.read(reinterpret_cast<char*>(buf.data()), (std::streamsize)want);
            std::streamsize n = in.gcount();
            if (n <= 0) break;

            out.write(reinterpret_cast<const char*>(buf.data()), n);
            if (!out) {
                err = "Write error (disk full?)";
                return false;
            }
            remain -= (unsigned long long)n;
        }

        out.write(reinterpret_cast<const char*>(tail.data()), (std::streamsize)tail.size());
        out.close();
        if (!out) {
            err = "Write error (disk full?)";
            return false;
        }
    }

    if (parts == 0) {
        err = "Source file is empty";
        return false;
    }
    return true;
}


static bool DoMerge(const fs::path& base, const fs::path& outPath,
    const Bytes& head, const Bytes& tail,
    int& parts, std::string& err)
{
    std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
    if (!out) {
        err = "Cannot create file: " + Str(outPath);
        return false;
    }

    Bytes buf(1024 * 1024);
    parts = 0;

    auto partName = [&](int n) {
        fs::path p = base;
        p += "-" + std::to_string(n) + ".path";
        return p;
        };

    auto fail = [&](const std::string& msg) {
        out.close();
        std::error_code ec;
        fs::remove(outPath, ec);
        err = msg;
        return false;
        };

    const long long hs = (long long)head.size();
    const long long ts = (long long)tail.size();

    while (true)
    {
        std::ifstream in(partName(parts + 1), std::ios::binary);
        if (!in) break;

        const std::string label = "Part " + std::to_string(parts + 1);

        in.seekg(0, std::ios::end);
        long long size = (long long)in.tellg();
        if (size < hs + ts)
            return fail(label + " is too small/corrupted");

        Bytes hbuf((size_t)hs), tbuf((size_t)ts);

        in.seekg(0);
        in.read(reinterpret_cast<char*>(hbuf.data()), (std::streamsize)hs);
        in.seekg((std::streamoff)(size - ts));
        in.read(reinterpret_cast<char*>(tbuf.data()), (std::streamsize)ts);
        if (!in)
            return fail("Read error in " + label);

        if (hbuf != head || tbuf != tail)
            return fail(label + " has wrong head/tail bytes");

        in.clear();
        in.seekg((std::streamoff)hs);
        long long remain = size - hs - ts;
        while (remain > 0)
        {
            size_t want = remain < (long long)buf.size() ? (size_t)remain : buf.size();
            in.read(reinterpret_cast<char*>(buf.data()), (std::streamsize)want);
            std::streamsize n = in.gcount();
            if (n <= 0)
                return fail("Read error in " + label);

            out.write(reinterpret_cast<const char*>(buf.data()), n);
            if (!out)
                return fail("Write error (disk full?)");
            remain -= n;
        }

        ++parts;
    }

    out.close();
    if (parts == 0) {
        std::error_code ec;
        fs::remove(outPath, ec);
        err = "Part not found: " + Str(partName(1));
        return false;
    }
    return true;
}


static void Usage()
{
    std::cout <<
        "Usage: split <mode> <file> [key1] [key2] [size_mb] [out]\n"
        "\n"
        "  mode     0 -> split file into parts (<out>-1.path, <out>-2.path, ...)\n"
        "           1 -> merge the parts back into one file\n"
        "  file     mode 0: the file to split\n"
        "           mode 1: first part (xxx-1.path) or the original file name\n"
        "  key1     head bytes file  (omit or \"-\" = default bytes)\n"
        "  key2     tail bytes file  (omit or \"-\" = default bytes)\n"
        "  size_mb  part size in MB, mode 0 only (default 12)\n"
        "  out      output name (omit or \"-\" = default)\n"
        "           mode 0 default: same name as file\n"
        "           mode 1 default: the original name (if a part file was given),\n"
        "                           otherwise <file>.merged\n"
        "\n"
        "Examples:\n"
        "  split 0 done.bin\n"
        "  split 0 done.bin k1.bin k2.bin 12\n"
        "  split 1 done.bin-1.path k1.bin k2.bin\n"
        "a program for splitting and merging files by Palat\n";
}


static std::string Arg(int argc, char* argv[], int i)
{
    if (i >= argc) return "";
    std::string s = Trim(argv[i]);
    return s == "-" ? "" : s;
}

int main(int argc, char* argv[])
{
    if (argc < 3)
    {
        Usage();
        return 1;
    }

    int mode = -1;
    try { mode = std::stoi(argv[1]); }
    catch (...) {}

    if (mode != 0 && mode != 1)
    {
        std::cout << "Error: mode must be 0 (split) or 1 (merge)\n\n";
        Usage();
        return 1;
    }

    std::string file = Arg(argc, argv, 2);
    std::string key1 = Arg(argc, argv, 3);
    std::string key2 = Arg(argc, argv, 4);
    std::string sizeStr = Arg(argc, argv, 5);
    std::string outName = Arg(argc, argv, 6);

    if (file.empty())
    {
        std::cout << "Error: no file given\n";
        return 1;
    }

    Bytes head, tail;
    std::string err;
    if (!GetMarkers(key1, key2, head, tail, err))
    {
        std::cout << "Error: " << err << "\n";
        return 1;
    }

    if (mode == 0)
    {
        // ---- split ----
        unsigned long long mb = 12;
        if (!sizeStr.empty()) mb = std::strtoull(sizeStr.c_str(), nullptr, 10);
        if (mb == 0)
        {
            std::cout << "Error: size_mb must be greater than 0\n";
            return 1;
        }

        fs::path src(file);
        fs::path outBase = ResolveOut(src, outName, src);

        int parts = 0;
        if (!DoSplit(src, outBase, mb * 1024ULL * 1024ULL, head, tail, parts, err))
        {
            std::cout << "Error: " << err << "\n";
            return 1;
        }

        std::cout << "Done: split into " << parts << " parts:\n  "
            << Str(outBase) << "-1.path ... " << Str(outBase) << "-" << parts << ".path\n";
        return 0;
    }
    fs::path base;
    bool fromPart = BaseFromPart(fs::path(file), base);
    if (!fromPart) base = fs::path(file);

    fs::path defOut = base;
    if (!fromPart) defOut += ".merged";
    fs::path outPath = ResolveOut(base, outName, defOut);

    if (fs::exists(outPath))
    {
        std::string a = Ask("File already exists: " + Str(outPath) + "\nOverwrite? (y/N)");
        if (a != "y" && a != "Y")
        {
            std::cout << "Cancelled.\n";
            return 1;
        }
    }

    int parts = 0;
    if (!DoMerge(base, outPath, head, tail, parts, err))
    {
        std::cout << "Error: " << err << "\n";
        return 1;
    }

    std::cout << "Done: merged " << parts << " parts into:\n  " << Str(outPath) << "\n";
    return 0;
}
