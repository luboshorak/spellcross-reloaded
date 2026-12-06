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

#ifndef other_H
#define other_H

#include <string>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdarg.h>
#include <vector>
#include <limits>

//using namespace std;

std::wstring char2wstring(const char* str);
std::wstring string2wstring(std::string str);
std::string wstring2string(const std::wstring& str);
std::wstring char2wstringCP1250(const char* str);
std::wstring char2wstringCP1252(const char* str);
std::wstring char2wstringCP852(const char* str);
std::wstring char2wstringCP895(const char* str);
char wchar2charCP895(wchar_t sym);
std::string wstring2stringCP895(std::wstring str);
std::string string_format(const std::string fmt,...);
bool iequals(const std::string& a,const std::string& b);

int wildcmp(const char* wild,const char* string);
void strcpy_noext(const char* dest,const char* src);
int hex2num(char hex);
char num2hex(int num);
std::string fix_no_duplicate_string(std::string str,std::vector<std::string>& list);

//int ostream_write_string(ofstream& fw,std::string &str);
//int ostream_write_string(std::ofstream& fw,std::string str);
//int ostream_write_string(std::ofstream& fw,const char* str);
//std::string istream_read_string(std::ifstream& fr);
//int ostream_write_u8(std::ofstream& fw,uint8_t val);
//int ostream_write_u16(std::ofstream& fw,uint16_t val);
//int ostream_write_u32(std::ofstream& fw,uint32_t val);
//int ostream_write_i32(std::ofstream& fw,int32_t val);
//uint32_t istream_read_u32(std::ifstream& fr);
//int32_t istream_read_i32(std::ifstream& fr);


void plot_line(uint8_t* buffer,uint8_t* buf_end,int buf_x,int buf_y,int x_size,uint8_t color,int x0,int y0,int x1,int y1);

void apply_gamma(uint8_t* pal,double gamma);

int mod(int x,int y);
double rand(double min,double max);
double randexp(double pow,double limit=1e9);
double randgman(double shape,double scale,double max=1e9,double min=0);

/*template <class charT,class Traits>
class ofstreamext : public basic_ofstream<charT,Traits> {
public:
    ofstreamext(const char* name)
        : std::basic_ofstream<charT,Traits>(name) {}
    
    basic_ofstream<charT,Traits>& write(uint32_t data){
        
    };

};*/

//template <class charT,class Traits>
class ofstreamext : public std::ofstream {
public:
    ofstreamext(const char* name,int options)
        : std::ofstream(name,options) {};
    ofstreamext(std::string name,int options)
        : std::ofstream(name,options) {};
    ofstreamext(std::wstring name,int options)
        : std::ofstream(name,options) {};
    ~ofstreamext() = default;
    
    int write(const char *data, long size) {
        std::ofstream::write((const char*)data,size);
        return(0);
    };

    int write(uint32_t data) {
        std::ofstream::write((const char*)&data,sizeof(uint32_t));
        return(0);
    };

    int write(int32_t data) {
        std::ofstream::write((const char*)&data,sizeof(int32_t));
        return(0);
    };

    int write(uint16_t data) {
        std::ofstream::write((const char*)&data,sizeof(uint16_t));
        return(0);
    };

    int write(int16_t data) {
        std::ofstream::write((const char*)&data,sizeof(int16_t));
        return(0);
    };

    int write(uint8_t data) {
        std::ofstream::write((const char*)&data,sizeof(uint8_t));
        return(0);
    };

    int write(int8_t data) {
        std::ofstream::write((const char*)&data,sizeof(int8_t));
        return(0);
    };

    // write string with 16bit size prefix
    int write_str_p16(const char *data) {
        const size_t size_with_terminator = std::strlen(data) + 1;
        if (size_with_terminator > std::numeric_limits<uint16_t>::max()) {
            return(1);  // Cannot represent the length in a 16-bit prefix.
        }
        const uint16_t len = static_cast<uint16_t>(size_with_terminator);
        std::ofstream::write(reinterpret_cast<const char*>(&len),sizeof(uint16_t));
        std::ofstream::write(data,len);
        return(0);
    };

    /*int write(std::string& data) {
        return(write(data.c_str()));
    };*/

    int write_str_p16(std::string data) {
        return(write_str_p16(data.c_str()));
    };

};


class ifstreamext : public std::ifstream {
public:
    ifstreamext(const char* name,int options)
        : std::ifstream(name,options) {};
    ifstreamext(std::string name,int options)
        : std::ifstream(name,options) {};
    ifstreamext(std::wstring name,int options)
        : std::ifstream(name,options) {};
    ~ifstreamext() = default;

    uint32_t read_u32(){
        uint32_t val;
        std::ifstream::read((char*)&val,sizeof(uint32_t));
        return(val);
    };

    int32_t read_i32() {
        int32_t val;
        std::ifstream::read((char*)&val,sizeof(int32_t));
        return(val);
    };

    uint16_t read_u16() {
        uint16_t val;
        std::ifstream::read((char*)&val,sizeof(uint16_t));
        return(val);
    };

    int16_t read_i16() {
        int16_t val;
        std::ifstream::read((char*)&val,sizeof(int16_t));
        return(val);
    };

    uint8_t read_u8() {
        uint8_t val;
        std::ifstream::read((char*)&val,sizeof(uint8_t));
        return(val);
    };

    int8_t read_i8() {
        int8_t val;
        std::ifstream::read((char*)&val,sizeof(int8_t));
        return(val);
    };
  
    // read string item with size prefix (16bit)
    std::string read_str_p16()
    {
        uint16_t len = read_u16();
        std::string str(len,'\0');
        std::ifstream::read(str.data(),len);
        str.resize(len-1);
        return(str);
    }

};


/*class ofstreamext : public basic_ofstream<char,char_traits<char>>
{
public:
    void write(uint32_t u32);
};*/

// write numeric
/*void fwrite_num(ofstream &fw, uint32_t u32)
{
    fw.write((char*)&u32, sizeof(uint32_t));
}
void fwrite_num(ofstream& fw,uint16_t u16)
{
    fw.write((char*)&u16,sizeof(uint16_t));
}
// write string with size prefix
void fwrite_string(ofstream& fw,string str)
{
    uint16_t len = str.size()+1;
    fw.write((char*)&len,sizeof(uint16_t));
    fw.write((char*)str.c_str(),len);
}*/


#endif




