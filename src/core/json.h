// JSON mínimo para las sesiones: un árbol de valores, lectura estricta y escritura legible.
#pragma once
#include <string>
#include <utility>
#include <vector>

namespace core {

struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool b = false;
    double num = 0;
    std::string str;  // UTF-8
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;  // conserva el orden

    static Json Number(double v);
    static Json String(std::string v);
    static Json Bool(bool v);
    static Json Array();
    static Json Object();
    Json& Add(Json v);                            // al final de un array
    Json& Set(const std::string& key, Json v);    // en un objeto
    const Json* Get(const std::string& key) const;
    // Lectura cómoda con valor por defecto si falta o es de otro tipo.
    double NumberOr(const std::string& key, double def) const;
    std::string StringOr(const std::string& key, const std::string& def) const;
    bool BoolOr(const std::string& key, bool def) const;
};

// Devuelve false (y un mensaje con la posición) si el texto no es JSON válido. Limita la profundidad.
bool ParseJson(const std::string& text, Json* out, std::string* error);
std::string WriteJson(const Json& v);

// UTF-8 <-> UTF-16 (wstring de Windows). Las secuencias no válidas se cambian por U+FFFD.
std::string ToUtf8(const std::wstring& w);
std::wstring FromUtf8(const std::string& s);

}  // namespace core
