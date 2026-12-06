// Implementation of luau_check.h: Luau.Analysis with nether.d.luau and the
// runtime's require() rules. Built with exceptions on (Luau.Analysis needs them).

#include "luau_check.h"

#include "Luau/Ast.h"
#include "Luau/BuiltinDefinitions.h"
#include "Luau/Config.h"
#include "Luau/ConfigResolver.h"
#include "Luau/Error.h"
#include "Luau/FileResolver.h"
#include "Luau/Frontend.h"
#include "Luau/ToString.h"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::optional<std::string> read_text(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool ends_with(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// Module names are paths relative to the game folder: "main.luau", "lua/cfg.luau".
struct GameResolver : Luau::FileResolver {
    fs::path root;

    std::optional<Luau::SourceCode> readSource(const Luau::ModuleName& name) override {
        std::optional<std::string> text = read_text(root / name);
        if (!text) return std::nullopt;
        if (text->size() >= 3 && (*text)[0] == '\xEF' && (*text)[1] == '\xBB' && (*text)[2] == '\xBF') text->erase(0, 3);
        return Luau::SourceCode{*text, Luau::SourceCode::Module};
    }

    // The runtime's rules (engine/lua/src/lua_core.cpp, l_require).
    std::optional<Luau::ModuleInfo> resolveModule(const Luau::ModuleInfo* context, Luau::AstExpr* expr,
                                                  const Luau::TypeCheckLimits&) override {
        Luau::AstExprConstantString* str = expr ? expr->as<Luau::AstExprConstantString>() : nullptr;
        if (!str) return std::nullopt;
        std::string name(str->value.data, str->value.size);
        std::string base;
        const bool  relative = name.rfind("./", 0) == 0 || name.rfind("../", 0) == 0;
        if (relative) {
            std::string  dir   = context ? context->name : "";
            const size_t slash = dir.find_last_of('/');
            dir                = slash == std::string::npos ? "" : dir.substr(0, slash + 1);
            std::vector<std::string> parts;
            std::stringstream        ss(dir + name);
            std::string              part;
            while (std::getline(ss, part, '/')) {
                if (part.empty() || part == ".") continue;
                if (part == "..") {
                    if (parts.empty()) return std::nullopt;
                    parts.pop_back();
                } else {
                    parts.push_back(part);
                }
            }
            for (size_t i = 0; i < parts.size(); ++i) base += (i ? "/" : "") + parts[i];
        } else {
            base = name;
            if (base.find('/') == std::string::npos) std::replace(base.begin(), base.end(), '.', '/');
        }
        if (ends_with(base, ".luau")) base.resize(base.size() - 5);
        for (const char* suffix : {".luau", "/init.luau", ".lua"}) {
            const std::string candidate = base + suffix;
            if (fs::is_regular_file(root / candidate)) return Luau::ModuleInfo{candidate};
        }
        return std::nullopt;
    }
};

struct ModeResolver : Luau::ConfigResolver {
    Luau::Config config;
    const Luau::Config& getConfig(const Luau::ModuleName&, const Luau::TypeCheckLimits&) const override { return config; }
};

// Prints each diagnostic once (a module's errors come back with every file that
// requires it). False if it was already printed.
std::set<std::string> g_reported;

bool report(const char* file, const Luau::Location& loc, const char* kind, const std::string& message) {
    char where[48];
    snprintf(where, sizeof(where), "(%u,%u): ", loc.begin.line + 1, loc.begin.column + 1);
    if (!g_reported.insert(std::string(file) + where + kind + ": " + message).second) return false;
    fprintf(stderr, "%s%s%s: %s\n", file, where, kind, message.c_str());
    return true;
}

int check(const std::string& defs, const std::string& defs_name, const std::string& folder, std::vector<std::string> files,
          bool strict, bool old_solver) {
    GameResolver resolver;
    resolver.root = folder;
    ModeResolver config;
    config.config.mode = strict ? Luau::Mode::Strict : Luau::Mode::Nonstrict;
    Luau::FrontendOptions options;
    options.runLintChecks = true;
    Luau::Frontend frontend(old_solver ? Luau::SolverMode::Old : Luau::SolverMode::New, &resolver, &config, options);
    Luau::registerBuiltinGlobals(frontend, frontend.globals);

    Luau::LoadDefinitionFileResult loaded =
        frontend.loadDefinitionFile(frontend.globals, frontend.globals.globalScope, defs, "@nether", false, false);
    if (!loaded.success) {
        for (const Luau::ParseError& e : loaded.parseResult.errors) report(defs_name.c_str(), e.getLocation(), "SyntaxError", e.getMessage());
        if (loaded.module) {
            for (const Luau::TypeError& e : loaded.module->errors) report(defs_name.c_str(), e.location, "TypeError", Luau::toString(e));
        }
        fprintf(stderr, "%s: invalid definitions\n", defs_name.c_str());
        return -1;
    }
    Luau::freeze(frontend.globals.globalTypes);

    if (files.empty()) {
        for (auto it = fs::recursive_directory_iterator(folder); it != fs::recursive_directory_iterator(); ++it) {
            const std::string fname = it->path().filename().string();
            if (fname[0] == '.') {
                if (it->is_directory()) it.disable_recursion_pending();
                continue;
            }
            if (it->is_regular_file() && it->path().extension() == ".luau" && fname != "conf.luau") {
                files.push_back(fs::relative(it->path(), folder).generic_string());
            }
        }
        std::sort(files.begin(), files.end());
    }

    int errors = 0;
    for (const std::string& file : files) {
        Luau::CheckResult result = frontend.check(file);
        for (const Luau::TypeError& e : result.errors) {
            const std::string where = frontend.fileResolver->getHumanReadableModuleName(e.moduleName);
            const Luau::SyntaxError* syntax = Luau::get_if<Luau::SyntaxError>(&e.data);
            const bool               fresh  = syntax ? report(where.c_str(), e.location, "SyntaxError", syntax->message)
                                                     : report(where.c_str(), e.location, "TypeError",
                                                              Luau::toString(e, Luau::TypeErrorToStringOptions{frontend.fileResolver}));
            if (fresh) ++errors;
        }
        for (const Luau::LintWarning& w : result.lintResult.errors) {
            if (report(file.c_str(), w.location, Luau::LintWarning::getName(w.code), w.text)) ++errors;
        }
        for (const Luau::LintWarning& w : result.lintResult.warnings) {
            report(file.c_str(), w.location, Luau::LintWarning::getName(w.code), w.text);
        }
    }
    printf("%zu file(s) checked, %d error(s)\n", files.size(), errors);
    return errors;
}

}  // namespace

int nether_luau_check(const char* definitions, size_t definitions_size, const char* definitions_name, const char* folder,
                    const char* const* files, int file_count, bool strict, bool old_solver) {
    try {
        std::vector<std::string> list;
        for (int i = 0; i < file_count; ++i) list.emplace_back(files[i]);
        return check(std::string(definitions, definitions_size), definitions_name, folder, std::move(list), strict, old_solver);
    } catch (const std::exception& e) {
        fprintf(stderr, "luau check failed: %s\n", e.what());
        return -1;
    }
}
