// Ajustes en texto: una línea «clave=valor» por ajuste; las que empiezan por # son comentarios.
// Texto en UTF-8.
#pragma once
#include <map>
#include <string>

namespace core {

class Settings {
public:
    void Parse(const std::string& text);
    std::string Serialize() const;

    std::string Get(const std::string& key, const std::string& def = "") const;
    int GetInt(const std::string& key, int def) const;
    double GetDouble(const std::string& key, double def) const;
    bool GetBool(const std::string& key, bool def) const;
    void Set(const std::string& key, const std::string& value);
    void SetInt(const std::string& key, int v);
    void SetDouble(const std::string& key, double v);
    void SetBool(const std::string& key, bool v);
    bool Has(const std::string& key) const { return values_.count(key) != 0; }

private:
    std::map<std::string, std::string> values_;
};

// Atajo escrito como «Ctrl+Alt+D». La tecla es una letra, un dígito o F1..F24, en mayúsculas.
struct HotkeySpec {
    bool ctrl = false, alt = false, shift = false, win = false;
    std::string key;
};
bool ParseHotkey(const std::string& text, HotkeySpec* out);
std::string FormatHotkey(const HotkeySpec& h);

}  // namespace core
