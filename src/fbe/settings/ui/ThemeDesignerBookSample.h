#pragma once

#include "../../resource.h"

namespace ThemeDesignerBookSample
{
inline constexpr wchar_t Title[] = L"Сказка о рыбаке и рыбке";
inline constexpr wchar_t Author[] = L"Александр Сергеевич Пушкин";
inline constexpr wchar_t Annotation[] = L"Сказка в стихах о рыбаке и золотой рыбке.";
inline constexpr wchar_t History[] = L"1.0 — подготовлен демонстрационный отрывок.";
inline constexpr wchar_t Subtitle[] = L"Начало сказки";
inline constexpr wchar_t ImageName[] = L"fisherman.jpg";
inline constexpr wchar_t Quote[] = L"Старик ловил неводом рыбу,";
inline constexpr wchar_t QuoteEnd[] = L"Старуха пряла свою пряжу.";
inline constexpr wchar_t Verse[] = L"Жил старик со своею старухой";
inline constexpr wchar_t Sea[] = L"У самого синего\x00A0" L"моря;";
inline constexpr wchar_t Dwelling[] = L"Они жили в ветхой землянке";
inline constexpr wchar_t Years[] = L"Ровно тридцать лет и три года.";
inline constexpr wchar_t Note[] = L"Землянка — жилище, углублённое в землю.";
inline constexpr wchar_t Illustrator[] = L"Иван Билибин, 1908";

struct IllustrationData
{
    const BYTE* bytes;
    DWORD size;
};

inline IllustrationData Illustration()
{
    const HINSTANCE module = _Module.GetResourceInstance();
    const HRSRC resource = ::FindResourceW(module, MAKEINTRESOURCEW(IDR_THEME_DESIGNER_BOOK_ILLUSTRATION), RT_RCDATA);
    if(!resource) return {};
    const HGLOBAL data = ::LoadResource(module, resource);
    return {static_cast<const BYTE*>(::LockResource(data)), ::SizeofResource(module, resource)};
}
}
