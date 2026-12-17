// Edición de un texto de varias líneas: inserción, borrado y movimiento del cursor.
#pragma once
#include <string>

namespace core {

class TextEdit {
public:
    const std::wstring& Text() const { return text_; }
    size_t Caret() const { return caret_; }
    void Set(const std::wstring& t) { text_ = t, caret_ = t.size(); }

    void Insert(wchar_t c);        // '\r' y '\n' crean línea nueva; se ignoran otros controles
    void Insert(const std::wstring& s);
    void Backspace(bool word = false);
    void Delete(bool word = false);
    void Left(bool word = false);
    void Right(bool word = false);
    void Home();                   // inicio de la línea
    void End();                    // final de la línea
    void Up();
    void Down();

private:
    size_t LineStart(size_t pos) const;
    size_t LineEnd(size_t pos) const;
    size_t WordLeft(size_t pos) const;
    size_t WordRight(size_t pos) const;
    std::wstring text_;
    size_t caret_ = 0;
};

}  // namespace core
