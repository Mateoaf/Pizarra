#include "core/textedit.h"

#include <algorithm>
#include <cwctype>

namespace core {

void TextEdit::Insert(wchar_t c) {
    if (c == L'\r') c = L'\n';
    if (c < 32 && c != L'\n' && c != L'\t') return;
    if (c == L'\t') c = L' ';
    text_.insert(text_.begin() + caret_, c);
    ++caret_;
}

void TextEdit::Insert(const std::wstring& s) {
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\r' && i + 1 < s.size() && s[i + 1] == L'\n') continue;  // CRLF cuenta una vez
        Insert(s[i]);
    }
}

size_t TextEdit::LineStart(size_t pos) const {
    while (pos > 0 && text_[pos - 1] != L'\n') --pos;
    return pos;
}

size_t TextEdit::LineEnd(size_t pos) const {
    while (pos < text_.size() && text_[pos] != L'\n') ++pos;
    return pos;
}

size_t TextEdit::WordLeft(size_t pos) const {
    while (pos > 0 && std::iswspace(text_[pos - 1])) --pos;
    while (pos > 0 && !std::iswspace(text_[pos - 1])) --pos;
    return pos;
}

size_t TextEdit::WordRight(size_t pos) const {
    while (pos < text_.size() && !std::iswspace(text_[pos])) ++pos;
    while (pos < text_.size() && std::iswspace(text_[pos]) && text_[pos] != L'\n') ++pos;
    return pos;
}

void TextEdit::Backspace(bool word) {
    if (caret_ == 0) return;
    size_t from = word ? WordLeft(caret_) : caret_ - 1;
    text_.erase(from, caret_ - from);
    caret_ = from;
}

void TextEdit::Delete(bool word) {
    if (caret_ >= text_.size()) return;
    size_t to = word ? WordRight(caret_) : caret_ + 1;
    text_.erase(caret_, to - caret_);
}

void TextEdit::Left(bool word) {
    if (caret_ > 0) caret_ = word ? WordLeft(caret_) : caret_ - 1;
}

void TextEdit::Right(bool word) {
    if (caret_ < text_.size()) caret_ = word ? WordRight(caret_) : caret_ + 1;
}

void TextEdit::Home() { caret_ = LineStart(caret_); }
void TextEdit::End() { caret_ = LineEnd(caret_); }

void TextEdit::Up() {
    size_t start = LineStart(caret_);
    if (start == 0) {
        caret_ = 0;
        return;
    }
    size_t col = caret_ - start, prevStart = LineStart(start - 1);
    caret_ = std::min(prevStart + col, start - 1);
}

void TextEdit::Down() {
    size_t end = LineEnd(caret_);
    if (end >= text_.size()) {
        caret_ = text_.size();
        return;
    }
    size_t col = caret_ - LineStart(caret_), nextStart = end + 1;
    caret_ = std::min(nextStart + col, LineEnd(nextStart));
}

}  // namespace core
