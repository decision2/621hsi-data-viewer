#pragma once
#include <zlib.h>
// Independent buffers per export. DIBs are top-down BGRX, not RGBA.
static void pngInteger(std::string& s,unsigned n){
    for(int shift=24;shift>=0;shift-=8)s.push_back(char(n>>shift));
}
static void pngChunk(std::string& s,const char* name,const std::string& data){
    pngInteger(s,unsigned(data.size()));
    auto begin=s.size();
    s.append(name,4);s.append(data);
    pngInteger(s,crc32(0,reinterpret_cast<const Bytef*>(s.data()+begin),unsigned(data.size()+4)));
}
static bool savePixelPNG(const wstring& p,int width,int height,const BYTE* pixels){
    if(width<=0||height<=0||!pixels||uint64_t(width)*height>64000000)return false;
    try{
        std::string png("\x89PNG\r\n\x1a\n",8),header;
        pngInteger(header,width);pngInteger(header,height);
        header.append("\x08\x02\0\0\0",5);
        pngChunk(png,"IHDR",header);
        std::vector<Bytef> rgb((size_t(width)*3+1)*height);
        auto out=rgb.data();
        for(int y=0;y<height;++y){
            *out++=0;
            for(int x=0;x<width;++x,pixels+=4){
                *out++=pixels[2];*out++=pixels[1];*out++=pixels[0];
            }
        }
        uLongf len=compressBound(uLong(rgb.size()));
        std::string compressed(len,0);
        if(compress2(reinterpret_cast<Bytef*>(&compressed[0]),&len,rgb.data(),uLong(rgb.size()),Z_BEST_SPEED)!=Z_OK)return false;
        compressed.resize(len);
        pngChunk(png,"IDAT",compressed);pngChunk(png,"IEND","");
        writeText(p,png);
        return true;
    }catch(...){return false;}
}
