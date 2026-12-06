//=============================================================================
// Spellcross Reloaded
// https://github.com/luboshorak/spellcross-reloaded
// CPAL-1.0 applies only to designated project-owned contributions.
// Previously granted MIT and third-party rights remain in force.
//=============================================================================
/*
 * The contents of this file are subject to the Common Public Attribution License Version 1.0 (the "License"); you may not use this file except in compliance with the License. You may obtain a copy of the License at https://opensource.org/license/cpal-1-0. The License is based on the Mozilla Public License Version 1.1 but Sections 14 and 15 have been added to cover use of software over a computer network and provide for limited attribution for the Original Developer. In addition, Exhibit A has been modified to be consistent with Exhibit B.
 * Software distributed under the License is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License for the specific language governing rights and limitations under the License.
 * The Original Code is Spellcross Reloaded restoration code covered by CPAL-1.0.
 * The Initial Developer and Original Developer of the Original Code is Luboš Horák. All portions of the code written by Luboš Horák and covered by this License are Copyright (c) 2026 Luboš Horák. All Rights Reserved.
 * Contributor: see docs/legal/AUTHORS.md and the Git history.
 * SPDX-License-Identifier: CPAL-1.0
 * Previously granted MIT rights are not withdrawn; see docs/legal/LICENSING.md.
 */

// -----------------------------------------------------------------------------
// Original code from the Spellcross Map Editor project:
// (c) 2021-2026, Stanislav Maslan, s.maslan@seznam.cz
// https://github.com/smaslan/spellcross-map-edit
// See docs/legal/LICENSES/MIT-Maslan.txt for the original MIT notice.
// -----------------------------------------------------------------------------

#include "other.h"

#include <string>
#include <filesystem>
#include <random>
#include <regex>
#include <limits>
#include <stdexcept>
#include <Windows.h>


// Windows wchar_t uses UTF-16. Replace deprecated codecvt with strict conversions.
std::wstring char2wstring(const char* str)
{
    if (!str)
        throw std::invalid_argument("Null UTF-8 string");
    const int required = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, str, -1, nullptr, 0);
    if (required == 0)
        throw std::range_error("Invalid UTF-8 string");

    std::wstring result(static_cast<size_t>(required), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, str, -1, result.data(), required) == 0)
        throw std::range_error("UTF-8 to UTF-16 conversion failed");
    result.pop_back(); // Exclude the terminating NUL included by -1.
    return result;
}

std::wstring string2wstring(std::string str)
{
    return char2wstring(str.c_str());
}

// Convert all UTF-16 code units to UTF-8, including embedded NULs.
std::string wstring2string(const std::wstring& str)
{
    if (str.empty())
        return {};
    if (str.size() > static_cast<size_t>(std::numeric_limits<int>::max()))
        throw std::length_error("UTF-16 string exceeds Windows API length limit");

    const int chars = static_cast<int>(str.size());
    const int required = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
        str.data(), chars, nullptr, 0, nullptr, nullptr);
    if (required == 0)
        throw std::range_error("Invalid UTF-16 string");

    std::string result(static_cast<size_t>(required), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
        str.data(), chars, result.data(), required, nullptr, nullptr) == 0)
        throw std::range_error("UTF-16 to UTF-8 conversion failed");
    return result;
}

// Original Polish language tables use Windows-1250, not UTF-8.
// Undefined code-page bytes are replaced so a damaged label cannot abort loading.
std::wstring char2wstringCP1250(const char* str)
{
    static constexpr wchar_t codes[] =
        L"\u20AC\uFFFD\u201A\uFFFD\u201E\u2026\u2020\u2021\uFFFD\u2030\u0160\u2039\u015A\u0164\u017D\u0179"
        L"\uFFFD\u2018\u2019\u201C\u201D\u2022\u2013\u2014\uFFFD\u2122\u0161\u203A\u015B\u0165\u017E\u017A"
        L"\u00A0\u02C7\u02D8\u0141\u00A4\u0104\u00A6\u00A7\u00A8\u00A9\u015E\u00AB\u00AC\u00AD\u00AE\u017B"
        L"\u00B0\u00B1\u02DB\u0142\u00B4\u00B5\u00B6\u00B7\u00B8\u0105\u015F\u00BB\u013D\u02DD\u013E\u017C"
        L"\u0154\u00C1\u00C2\u0102\u00C4\u0139\u0106\u00C7\u010C\u00C9\u0118\u00CB\u011A\u00CD\u00CE\u010E"
        L"\u0110\u0143\u0147\u00D3\u00D4\u0150\u00D6\u00D7\u0158\u016E\u00DA\u0170\u00DC\u00DD\u0162\u00DF"
        L"\u0155\u00E1\u00E2\u0103\u00E4\u013A\u0107\u00E7\u010D\u00E9\u0119\u00EB\u011B\u00ED\u00EE\u010F"
        L"\u0111\u0144\u0148\u00F3\u00F4\u0151\u00F6\u00F7\u0159\u016F\u00FA\u0171\u00FC\u00FD\u0163\u02D9";
    std::wstring result;
    while (*str)
    {
        const auto code = static_cast<unsigned char>(*str++);
        result.push_back(code < 128 ? static_cast<wchar_t>(code) : codes[code - 128]);
    }
    return result;
}

// Western single-byte text in the Italian retail tables (including accented vowels).
std::wstring char2wstringCP1252(const char* str)
{
    static constexpr wchar_t codes[] =
        L"\u20AC\uFFFD\u201A\u0192\u201E\u2026\u2020\u2021\u02C6\u2030\u0160\u2039\u0152\uFFFD\u017D\uFFFD"
        L"\uFFFD\u2018\u2019\u201C\u201D\u2022\u2013\u2014\u02DC\u2122\u0161\u203A\u0153\uFFFD\u017E\u0178"
        L"\u00A0\u00A1\u00A2\u00A3\u00A4\u00A5\u00A6\u00A7\u00A8\u00A9\u00AA\u00AB\u00AC\u00AD\u00AE\u00AF"
        L"\u00B0\u00B1\u00B2\u00B3\u00B4\u00B5\u00B6\u00B7\u00B8\u00B9\u00BA\u00BB\u00BC\u00BD\u00BE\u00BF"
        L"\u00C0\u00C1\u00C2\u00C3\u00C4\u00C5\u00C6\u00C7\u00C8\u00C9\u00CA\u00CB\u00CC\u00CD\u00CE\u00CF"
        L"\u00D0\u00D1\u00D2\u00D3\u00D4\u00D5\u00D6\u00D7\u00D8\u00D9\u00DA\u00DB\u00DC\u00DD\u00DE\u00DF"
        L"\u00E0\u00E1\u00E2\u00E3\u00E4\u00E5\u00E6\u00E7\u00E8\u00E9\u00EA\u00EB\u00EC\u00ED\u00EE\u00EF"
        L"\u00F0\u00F1\u00F2\u00F3\u00F4\u00F5\u00F6\u00F7\u00F8\u00F9\u00FA\u00FB\u00FC\u00FD\u00FE\u00FF";
    std::wstring result;
    while (*str)
    {
        const auto code = static_cast<unsigned char>(*str++);
        result.push_back(code < 128 ? static_cast<wchar_t>(code) : codes[code - 128]);
    }
    return result;
}

// convert char str to wstring using CZ CP852 encoding
std::wstring char2wstringCP852(const char* str)
{
    std::wstring codes = {L"ÇüéâäůćçłëŐőîŹÄĆ"
                     L"ÉĹĺôöĽľŚśÖÜŤťŁ×č"
                     L"áíóúĄąŽžĘę¬źČş«»"
                     L"░▒▓│┤ÁÂĚŞ╣║╗╝Żż┐"
                     L"└┴┬├─┼Ăă╚╔╩╦╠═╬¤"
                     L"đĐĎËďŇÍÎě┘┌█▄ŢŮ▀"
                     L"ÓßÔŃńňŠšŔÚŕŰýÝţ´"
                     L" ˝˛ˇ˘§÷¸°¨˙űŘř■ "};
    
    std::wstring result;
    result.resize(strlen(str));
    wchar_t *data = result.data();
    while(*str)
    {
        int code = (unsigned)(unsigned char)*str++;
        wchar_t wcode = code;
        if(code >= 128)
            wcode = codes.data()[code-128];
        *data++ = wcode;
    }
    return(result);
}

// convert char str to wstring using CZ CP895 encoding
std::wstring char2wstringCP895(const char* str)
{
    std::wstring codes ={ L"ČüéďäĎŤčěĚĹÍľĺÄÁ"
                     L"ÉžŽôöÓůÚýÖÜŠĽÝŘť"
                     L"áíóúňŇŮÔšřŕŔ¼§«»"
                     L"░▒▓│┤╡╢╖╕╣║╗╝╜╛┐"
                     L"└┴┬├─┼╞╟╚╔╩╦╠═╬╧"
                     L"╨╤╥╙╘╒╓╫╪┘┌█▄▌▐▀"
                     L"αßΓπΣσµτΦΘΩδ∞φε∩"
                     L"≡±≥≤⌠⌡÷≈°∙·√ⁿ²■ "};

    std::wstring result;
    result.resize(strlen(str));
    wchar_t* data = result.data();
    while(*str)
    {
        int code = (unsigned)(unsigned char)*str++;
        wchar_t wcode = code;
        if(code >= 128)
            wcode = codes.data()[code-128];
        *data++ = wcode;
    }
    return(result);
}

// convert unicode symbol to char using CP895 table
char wchar2charCP895(wchar_t sym)
{
    std::wstring codes = {L"ČüéďäĎŤčěĚĹÍľĺÄÁ"
                     L"ÉžŽôöÓůÚýÖÜŠĽÝŘť"
                     L"áíóúňŇŮÔšřŕŔ¼§«»"
                     L"░▒▓│┤╡╢╖╕╣║╗╝╜╛┐"
                     L"└┴┬├─┼╞╟╚╔╩╦╠═╬╧"
                     L"╨╤╥╙╘╒╓╫╪┘┌█▄▌▐▀"
                     L"αßΓπΣσµτΦΘΩδ∞φε∩"
                     L"≡±≥≤⌠⌡÷≈°∙·√ⁿ²■ "};
    if(sym < 128)
        return(char(sym));
    const auto unisym = codes.find(sym);
    if(unisym == std::wstring::npos)
        return(' ');
    return(static_cast<char>(128 + unisym));
}

// convert wstring using CZ CP895 encoding to string
std::string wstring2stringCP895(std::wstring str)
{
    std::string result;
    result.assign(str.size(),'\0');
    for(int k = 0; k < str.size(); k++)        
        result[k] = wchar2charCP895(str[k]);
    return(result);
}


// compare wildcard string to string
int wildcmp(const char* wild,const char* string)
{
    // Written by Jack Handy - <A href="mailto:jakkhandy@hotmail.com">jakkhandy@hotmail.com</A>
    const char* cp = NULL,* mp = NULL;

    while((*string) && (*wild != '*')) {
        if((*wild != *string) && (*wild != '?')) {
            return 0;
        }
        wild++;
        string++;
    }

    while(*string) {
        if(*wild == '*') {
            if(!*++wild) {
                return 1;
            }
            mp = wild;
            cp = string+1;
        }
        else if((*wild == *string) || (*wild == '?')) {
            wild++;
            string++;
        }
        else {
            wild = mp;
            string = cp++;
        }
    }

    while(*wild == '*') {
        wild++;
    }
    return !*wild;
}

// copy string with no extension, assuming destiantion has enough space!
void strcpy_noext(const char *dest, const char *src)
{
    char *ptr = (char*)dest;
    while(*src && *src != '.')
        *ptr++ = *src++;
    *ptr = '\0';
}

// convert single hex digit to int
int hex2num(char hex)
{
    if(hex >= '0' && hex <= '9')
        return(hex - '0');
    if(hex >= 'A' && hex <= 'F')
        return(hex - 'A' + 10);
    return(-1);
}
// convert single digit num to ascii char
char num2hex(int num)
{
    if(num >= 0 && num <= 9)
        return(num + '0');
    if(num >= 0x0A && num <= 0x0F)
        return(num - 0x0A + 'A');
    return('_');
}


std::string string_format(const std::string fmt,...) {
    int size = ((int)fmt.size()) * 2 + 50;   // Use a rubric appropriate for your code
    std::string str;
    va_list ap;
    while(1) {     // Maximum two passes on a POSIX system...
        str.resize(size);
        va_start(ap,fmt);
        int n = vsnprintf((char*)str.data(),size,fmt.c_str(),ap);
        va_end(ap);
        if(n > -1 && n < size) {  // Everything worked
            str.resize(n);
            return str;
        }
        if(n > -1)  // Needed size returned
            size = n + 1;   // For null char
        else
            size *= 2;      // Guess at a larger size (OS specific)
    }
    return str;
}

// compare strings case insensitive
bool iequals(const std::string& a,const std::string& b)
{
    return std::equal(a.begin(),a.end(),
        b.begin(),b.end(),
        [](char a,char b) {
            return std::tolower(a) == std::tolower(b);
        });
}

// checks string for duplicates in the list, modify it to not be duplicate, like e.g. "my string 1" to "my string 2", etc.
std::string fix_no_duplicate_string(std::string str, std::vector<std::string> &list)
{
    while(std::find(list.begin(), list.end(), str) != list.end())
    {
        std::regex secexp("(.*\\D+)(\\d*$)");
        std::smatch match;
        std::regex_search(str,match,secexp);
        if(match.size() != 3)
        {
            // failed
            return(str);
        }
        std::string prefix = match[1];
        std::string num = match[2];
        if(num.empty())
            num = " 1";
        else
            num = std::to_string(std::stoi(num) + 1);
        str = prefix + num;
    }
    return(str);
}


// write string with string size prefix (16bit)
/*int ostream_write_string(std::ofstream& fw,std::string &str)
{
    return(ostream_write_string(fw,str.c_str()));
}
int ostream_write_string(std::ofstream& fw,std::string str)
{
    return(ostream_write_string(fw, str.c_str()));
}
int ostream_write_string(std::ofstream& fw, const char *str)
{
    uint16_t len = std::strlen(str) + 1;
    fw.write((char*)&len,sizeof(uint16_t));
    fw.write(str,len);
    return(0);
}*/

// read string item with size prefix (16bit)
/*std::string istream_read_string(std::ifstream& fr)
{
    uint16_t len;
    fr.read((char*)&len,sizeof(uint16_t));
    std::string str(len,'\0');
    //str.reserve(len + 1);
    fr.read(str.data(),len);
    str.resize(len-1);
    return(str);
}*/

// write u8 value
/*int ostream_write_u8(std::ofstream& fw,uint8_t val)
{
    fw.write((char*)&val,sizeof(uint8_t));
    return(0);
}*/

// write u16 value
/*int ostream_write_u16(std::ofstream& fw,uint16_t val)
{
    fw.write((char*)&val,sizeof(uint16_t));
    return(0);
}*/

// write u32 value
/*int ostream_write_u32(std::ofstream& fw,uint32_t val)
{
    fw.write((char*)&val,sizeof(uint32_t));
    return(0);
}*/

// write i32 value
/*int ostream_write_i32(std::ofstream& fw,int32_t val)
{
    fw.write((char*)&val,sizeof(int32_t));
    return(0);
}*/

// read uint32_t
/*uint32_t istream_read_u32(std::ifstream& fr)
{
    uint32_t val;
    fr.read((char*)&val,sizeof(uint32_t));
    return(val);
}*/

// read int32_t
/*int32_t istream_read_i32(std::ifstream& fr)
{
    int32_t val;
    fr.read((char*)&val,sizeof(int32_t));
    return(val);
}*/



// write u32 to ofstream
/*basic_ofstream<charT,Traits> &write(uint32_t data)
{
    this->write((char*)&data, sizeof(uint32_t));
}*/



// Bresneham algorithm (based on GitHub/bert algorithm)
void plot_line(uint8_t* buffer,uint8_t* buf_end,int buf_x,int buf_y,int x_size,uint8_t color,int x0,int y0,int x1,int y1)
{
    int dx =  abs(x1 - x0),sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0),sy = y0 < y1 ? 1 : -1;
    int err = dx + dy,e2; /* error value e_xy */

    for(;;) {  /* loop */
        uint8_t* pix = &buffer[buf_x + x0 + (buf_y + y0) * x_size];
        if(pix >= buffer && pix < buf_end)
            *pix = color;
        if(x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if(e2 >= dy) { err += dy; x0 += sx; } /* e_xy+e_x > 0 */
        if(e2 <= dx) { err += dx; y0 += sy; } /* e_xy+e_y < 0 */
    }
}

// apply gamma to given palette
void apply_gamma(uint8_t *pal, double gamma)
{
    for(int k = 0; k < 256*3; k++)
        *pal++ = (uint8_t)(pow((double)*pal / 255.0,1.0 / gamma) * 255.0);
}

// correct modulo
int mod(int x, int y) {
    if(y == -1) return 0;
    return x - y * (x / y - (x % y && (x ^ y) < 0));
}

// generate random number in range min-max, uniform distribution
double rand(double min,double max)
{
    static std::default_random_engine re((unsigned)std::chrono::system_clock::now().time_since_epoch().count());
    std::uniform_real_distribution<double> unif(min,max);
    return(unif(re));
}

// generate exponential random number with max value limit
double randexp(double pow,double limit)
{
    static std::default_random_engine re((unsigned)std::chrono::system_clock::now().time_since_epoch().count());
    std::exponential_distribution<double> distribution(pow);
    double num;
    do{
        num = distribution(re);
    }while(num > limit && limit > 1e-3);
    return(num);    
}

// generate gamma distribution number normalized, so maximum PDF is 1.0, with optional maximum output limits
double randgman(double shape,double scale,double max, double min)
{
    static std::default_random_engine re((unsigned)std::chrono::system_clock::now().time_since_epoch().count());
    std::gamma_distribution<double> distribution(shape,scale);
    
    // maximum of PDF
    double imode = 1.0/((shape - 1.0)*scale);
    
    // get random number lower than limit
    double num;
    do {
        num = distribution(re)*imode;
    } while(num > max || num < min);

    return(num);
}



