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

#include "../source/advanced_rendering.h"
#include "../source/tactical_filters.h"
#include "../source/render_rows.h"
#include "../source/legacy_rgb.h"
#include <cassert>
#include <array>
#include <vector>
#include <cstring>

int main()
{
    using namespace spellcross_enhanced;
    assert(Relief(2,2,2,2,2) == 0);
    assert(Relief(1,3,2,2,2) > 0);
    assert(Relief(3,1,2,2,2) < 0);
    assert(Contact(40,20,40,20,20,10,8) == -8);
    assert(Contact(60,20,40,20,20,10,8) == 0);
    assert(Contact(45,20,40,20,20,10,8) < 0);
    ContactRows cachedShadows;
    for(unsigned mask=0;mask<8;++mask)
        for(int y=-40;y<=40;++y)
            for(int x=-20;x<=120;++x)
            {
                int expected=0;
                if(mask&1) expected=(std::min)(expected,Contact(x,y,47,4,35,15,21));
                if(mask&2) expected=(std::min)(expected,Contact(x,y,46,3,31,13,24));
                if(mask&4) expected=(std::min)(expected,Contact(x,y,54,5,28,12,13));
                assert(ContactRows::At(cachedShadows.Get(mask,y),x)==expected);
            }
    std::array<std::uint8_t,768> colors{};
    for(int i=0;i<256;++i)
        colors[i*3]=colors[i*3+1]=colors[i*3+2]=static_cast<std::uint8_t>(i);
    Palette palette;
    assert(palette.Map(120,-8)==120);
    palette.Prepare(colors.data());
    assert(palette.Map(120,-8)<palette.Map(120,0));
    assert(palette.Map(120,4)>palette.Map(120,0));
    for(int shade=-20;shade<=20;++shade)
    {
        assert(palette.Map(0,shade)==0);
        for(int i=240;i<256;++i) assert(palette.Map(static_cast<std::uint8_t>(i),shade)==i);
        for(int i=1;i<240;++i) { const auto v=palette.Map(static_cast<std::uint8_t>(i),shade); assert(v>0&&v<240); }
    }
    // A native scanline with transparent and animated water pixels.
    std::vector<std::uint8_t> sprite(2*sizeof(int)+4);
    int offset=0, count=4;
    std::memcpy(sprite.data(),&offset,sizeof(int));
    std::memcpy(sprite.data()+sizeof(int),&count,sizeof(int));
    sprite[2*sizeof(int)]=0; sprite[2*sizeof(int)+1]=120;
    sprite[2*sizeof(int)+2]=245; sprite[2*sizeof(int)+3]=120;
    std::array<std::uint8_t,8> buffer{}; buffer.fill(254);
    GroundLight light; light.relief=-5;
    DrawGround(sprite,1,0,buffer.data(),buffer.size(),4,0,0,palette,light);
    assert(buffer[0]==254 && buffer[1]<120 && buffer[2]==245 && buffer[3]<120);
    assert(buffer[4]==254);
    auto second=buffer;
    DrawGround(sprite,1,0,second.data(),second.size(),4,0,0,palette,light);
    assert(second==buffer);
    buffer.fill(254);
    DrawGround(sprite,1,0,buffer.data(),buffer.size(),4,-2,0,palette,light);
    assert(buffer[0]==245 && buffer[1]<120 && buffer[2]==254 && buffer[3]==254);
    buffer.fill(254);
    DrawGround(sprite,1,0,buffer.data(),buffer.size(),4,0,-1,palette,light);
    for(auto b:buffer) assert(b==254);
    // RGB lighting creates new colours instead of rounding back to a
    // 256-entry palette; strong shadows and material variation remain visible.
    const std::uint8_t sand[3]={170,125,75};
    const auto neutral=ShadeRGB(sand,0,false);
    const auto shadow=ShadeRGB(sand,-20,false);
    const auto sun=ShadeRGB(sand,15,false);
    assert(shadow[0]<neutral[0] && sun[0]>neutral[0]);
    assert(neutral[0]-neutral[2]>sand[0]-sand[2]);
    const std::uint8_t nightGreen[3]={0,180,0};
    const auto night=ShadeRGB(nightGreen,20,true);
    assert(night[0]==0 && night[2]==0 && night[1]>180);
    assert(MakeTag(245,10)==0 && MakeTag(0,0)==0);
    assert(TagMaterial(MakeTag(245,0,Material::Water))==Material::Water);
    assert(MakeTag(250,0,Material::Water)==0);
    const RGB waterColour{32,88,152};
    {
        const std::array<int,3> noGlow{0,0,0},glow{120,120,120};
        assert(BloomSource(RGB{100,100,100})==RGB{});
        assert(BloomSource(RGB{255,255,255})==(RGB{255,255,255}));
        assert(ApplyPostprocess(waterColour,glow,0,0,100,100,0,0,0,0,false)==waterColour);
        assert(ApplyPostprocess(waterColour,glow,50,50,100,100,100,0,0,0,false)[0]>waterColour[0]);
        assert(ApplyPostprocess(waterColour,noGlow,0,0,100,100,0,0,100,0,false)[2]<
            ApplyPostprocess(waterColour,noGlow,50,50,100,100,0,0,100,0,false)[2]);
        assert(ApplyPostprocess(RGB{0,80,0},glow,1,1,10,10,100,100,100,100,true)[0]==0);
        assert(ApplyPostprocess(RGB{},noGlow,1,1,10,10,0,100,100,100,false)==RGB{});
    }
    {
        GroundSurface surface;
        surface.Reset(64,48,0,0,true);
        for(int y=0;y<48;++y) for(int x=0;x<64;++x) surface.Write(x,y,MakeTag(120,0));
        std::vector<std::uint8_t> pixels(64*48,120);
        const std::uint8_t silhouette[]={120,120,0,0xFD};
        surface.Write(15,24,0);
        {
            GroundOcclusionScope scope(&surface,pixels.data(),64,false,0,0,100,33,100,8,true);
            const auto* observer=ObserveGround(pixels.data(),64);
            {
                ShadowCasterScope caster(24,true);
                observer->Span(pixels.data()+24*64+20,4,silhouette,1,PixelLayer::Unit,0xFD,0xFD);
                observer->Span(pixels.data()+5*64+40,4,silhouette,1,PixelLayer::Scenery);
                assert(surface.WeatherAt(20,24,120));
                assert(!surface.WeatherAt(20,24,121));
                assert(!surface.WeatherAt(23,24,0xFD));
                observer->Span(pixels.data()+24*64+20,1,nullptr,1,PixelLayer::Overlay);
                assert(!surface.WeatherAt(20,24,120));
            }
            { ShadowCasterScope caster(30,true,false);
              observer->Span(pixels.data()+30*64+45,2,silhouette,1,PixelLayer::Unit); }
        }
        surface.ApplyShadows();
        assert(TagShade(surface.At(18,24))<0);
        assert(TagShade(surface.At(13,24))>TagShade(surface.At(18,24)));
        assert(!surface.At(15,24));
        assert(TagShade(surface.At(38,5))==0);
        assert(TagShade(surface.At(43,30))==0);
        assert(ApplyAtmosphereV2(waterColour,3,0,20,20,0,false)==waterColour);
        assert(ApplyAtmosphereV2(waterColour,0,100,20,20,0,false)==waterColour);
    }
    for(int mode=0;mode<=4;++mode)
    {
        assert(ApplyAtmosphere(waterColour,mode,0,100,200,30,false)==waterColour);
        bool changed=false,animated=false;
        for(int y=0;y<180;++y) for(int x=0;x<180;++x)
        {
            const auto weather=ApplyAtmosphere(waterColour,mode,100,x,y,0,false);
            changed|=weather!=waterColour;
            animated|=weather!=ApplyAtmosphere(waterColour,mode,100,x,y,60,false);
            const auto green=ApplyAtmosphere(RGB{0,80,0},mode,100,x,y,60,true);
            assert(green[0]==0&&green[2]==0);
        }
        assert(changed==(mode!=0)&&animated==(mode!=0));
    }
    assert(IsWaterTag(MakeTag(245,0,Material::Water)));
    assert(!IsWaterTag(0)&&IsWaterTag(MakeTag(118,0,Material::Water)));
    assert(StockWaterFamily("MTA0B_07")&&StockWaterFamily("RKA1_044")&&!StockWaterFamily("DMA0_049"));
    assert(StockWaterSurfaceIndex(118)&&StockWaterSurfaceIndex(114)&&!StockWaterSurfaceIndex(49)&&!StockWaterSurfaceIndex(250));
    std::uint8_t waterPal[256][3]{};
    assert(!StockWaterPalette(waterPal));
    waterPal[114][1]=82;waterPal[114][2]=115;
    waterPal[118][0]=16;waterPal[118][1]=74;waterPal[118][2]=107;
    waterPal[119][1]=66;waterPal[119][2]=107;
    assert(StockWaterPalette(waterPal));
    assert(!IsWaterTag(MakeTag(100,0,Material::Wet)));
    assert(ApplyWater(waterColour,21,35,0,0,false)==waterColour);
    assert(ApplyWater(RGB{},21,35,30,100,false)==RGB{});
    assert(ApplyWater(waterColour,21,35,0,100,false)!=ApplyWater(waterColour,21,35,40,100,false));
    assert(ApplyWater(waterColour,21,35,0,100,false)==ApplyWater(waterColour,21,35,128,100,false));
    {
        bool changed=false,animated=false,cyclingStronger=false;
        for(int y=-256;y<256;y+=4) for(int x=-256;x<256;x+=4)
        {
            const RGB base={40,90,140};
            const auto v=ApplyWaterV2(base,x,y,0,100,false,false);
            const auto strong=ApplyWaterV2(base,x,y,0,100,true,false);
            assert(ApplyWaterV2(base,x,y,0,0,false,false)==base);
            assert(ApplyWaterV2(RGB{},x,y,0,100,true,false)==RGB{});
            assert(ApplyWaterV2(base,x,y,128,100,false,false)==v);
            const auto night=ApplyWaterV2(base,x,y,0,100,true,true);
            assert(night[0]==base[0]&&night[2]==base[2]);
            const auto next=ApplyWaterV2(base,x+4,y,0,100,false,false);
            for(int c=0;c<3;++c)
            {
                assert(std::abs(int(v[c])-int(base[c]))<=(int(base[c])*14+50)/100);
                assert(std::abs(int(strong[c])-int(base[c]))<=(int(base[c])*20+50)/100);
                assert(std::abs(int(v[c])-int(next[c]))<=4);
            }
            changed|=v!=base;
            animated|=v!=ApplyWaterV2(base,x,y,40,100,false,false);
            cyclingStronger|=std::abs(int(strong[2])-int(base[2]))>std::abs(int(v[2])-int(base[2]));
        }
        assert(changed&&animated&&cyclingStronger);
    }
    const auto mix=BlendMaterialDetail({20,-10},{-10,15},Material::Grass);
    assert(mix.light==2&&mix.tint==5);
    {
        GroundSurface surface;
        surface.Reset(4,4,0,0);
        GroundLight light{};
        std::vector<std::uint8_t> row(2*sizeof(int)+4);
        int off=0,count=4;
        std::memcpy(row.data(),&off,sizeof(int));
        std::memcpy(row.data()+sizeof(int),&count,sizeof(int));
        row[2*sizeof(int)]=245;row[2*sizeof(int)+1]=250;row[2*sizeof(int)+2]=120;
        assert(ContainsWaterCycle(row,1));
        surface.Mark(row,1,0,0,0,&light,false,Material::Wet,false,nullptr,100,true);
        assert(TagMaterial(surface.At(0,0))==Material::Water);
        assert(!surface.At(1,0)&&TagMaterial(surface.At(2,0))==Material::Wet);
        surface.Mark(row,1,0,0,0,&light,false,Material::Wet,false,nullptr,100,true,true);
        assert(IsWaterTag(surface.At(0,0))&&!surface.At(1,0)&&IsWaterTag(surface.At(2,0)));
        surface.OccludeSpan(0,4,1);
        assert(!surface.At(0,0));
        surface.Mark(row,1,0,0,0,&light,false,Material::Wet,false);
        assert(!surface.At(0,0));
    }
    assert(ScaleShade(-20,50)==-10 && ScaleShade(20,0)==0 && ScaleShade(20,100)==20);
    const auto ungraded=ShadeRGB(sand,0,false,0);
    assert(ungraded[0]==sand[0] && ungraded[1]==sand[1] && ungraded[2]==sand[2]);
    assert(ShadeRGB(sand,-15,false,0)[0]<sand[0]);
    assert(ShadeRGB(sand,0,false,100)==neutral);
    {
        GroundSurface surface;
        surface.Reset(80,60,0,0);
        for(int y=0;y<60;++y) for(int x=0;x<80;++x)
            surface.Write(x,y,MakeTag(120,0,Material::Grass));
        const std::uint8_t silhouette[]={120,120,0,0,0,0,120,0xFD};
        // source y=10, ground contact y=30 => projection y=40, x+20
        surface.Write(30,40,0); // fog / protected ground
        surface.ProjectShadowSpan(10*80+10,80,8,silhouette,1,30,100,0xFD);
        surface.ProjectShadowSpan(10*80+10,80,8,silhouette,1,30,100,0xFD);
        // Foreground coverage after projection must still win.
        surface.OccludeSpan(40*80+36,80,1,nullptr,1,PixelLayer::Scenery);
        surface.ApplyShadows();
        assert(!surface.At(30,40));
        assert(TagShade(surface.At(31,40))==-24);
        assert(TagShade(surface.At(34,40))==0); // transparent gap
        assert(!surface.At(36,40));
        assert(TagShade(surface.At(37,40))==-8); // only fringe, not baked FD
        assert(TagShade(surface.At(5,15))==0);
        assert(TagMaterial(surface.At(31,40))==Material::Grass);
        // Identical silhouette at a lower height projects closer.
        surface.Reset(80,60,0,0);
        for(int y=0;y<60;++y) for(int x=0;x<80;++x) surface.Write(x,y,MakeTag(120,0));
        surface.ProjectShadowSpan(24*80+10,80,8,silhouette,1,30,100,0xFD);
        surface.ApplyShadows();
        assert(TagShade(surface.At(16,33))==-24 && TagShade(surface.At(31,40))==0);
        // Reversed illumination, shortened reach and a hard silhouette.
        surface.Reset(80,60,0,0);
        for(int y=0;y<60;++y) for(int x=0;x<80;++x) surface.Write(x,y,MakeTag(120,0));
        surface.ProjectShadowSpan(10*80+40,80,8,silhouette,1,30,100,0xFD,1,50,0);
        surface.ApplyShadows();
        assert(TagShade(surface.At(30,35))==-24);
        assert(TagShade(surface.At(30,34))==0);
        assert(TagShade(surface.At(60,40))==0);
        // Scope limits projection to actual unit/scenery writes.
        std::vector<std::uint8_t> pixels(80*60,120);
        surface.Reset(80,60,0,0);
        for(int y=0;y<60;++y) for(int x=0;x<80;++x) surface.Write(x,y,MakeTag(120,0));
        {
            GroundOcclusionScope scope(&surface,pixels.data(),80,false,100);
            const auto* observer=ObserveGround(pixels.data(),80);
            {
                ShadowCasterScope caster(30,true);
                observer->Span(pixels.data()+10*80+10,8,silhouette,1,PixelLayer::Unit,0xFD,0xFD);
                observer->Span(pixels.data()+10*80+50,8,silhouette,1,PixelLayer::Overlay);
            }
            observer->Span(pixels.data()+10*80+40,8,silhouette,1,PixelLayer::Scenery);
        }
        surface.ApplyShadows();
        assert(TagShade(surface.At(30,40))==-24);
        assert(TagShade(surface.At(60,40))==0 && TagShade(surface.At(70,40))==0);
        // Disabled strength keeps all receiving pixels unchanged.
        surface.Reset(80,60,0,0);
        surface.Write(30,40,MakeTag(120,0));
        surface.ProjectShadowSpan(10*80+10,80,8,silhouette,1,30,0,0xFD);
        surface.ApplyShadows();
        assert(TagShade(surface.At(30,40))==0);
    }
    for(int shade=-32;shade<=31;++shade)
    {
        const auto tag=MakeTag(120,shade);
        assert(TagIndex(tag)==120 && TagShade(tag)==shade);
    }
    assert(SurfaceDetail(42,91,false)==SurfaceDetail(42,91,false));
    bool varied=false;
    for(int i=1;i<32;++i) varied|=SurfaceDetail(i,91,false)!=SurfaceDetail(0,91,false);
    assert(varied);
    GroundSurface field;
    field.Reset(5,5,0,0);
    std::array<std::uint8_t,25> frame{};
    frame.fill(120);
    for(int y=0;y<5;++y) for(int x=0;x<5;++x) field.Write(x,y,MakeTag(120,3));
    assert(field.Match(frame.data(),frame.size(),5,2,2));
    frame[2*5+3]=42; // later sprite/overlay replaces a ground pixel
    assert(!field.Match(frame.data(),frame.size(),5,2,2));
    frame[2*5+3]=120;
    field.Write(3,2,0); // filtered tile overwrites metadata
    assert(!field.Match(frame.data(),frame.size(),5,2,2));
    // A same-colour foreground pixel must no longer receive terrain detail.
    field.Reset(5,5,0,0);
    for(int y=0;y<5;++y) for(int x=0;x<5;++x) field.Write(x,y,MakeTag(120,3));
    const std::uint8_t cover[]={0,120,0};
    {
        GroundOcclusionScope scope(&field,frame.data(),5);
        const auto* observer=ObserveGround(frame.data(),5);
        assert(observer && !ObserveGround(frame.data(),4));
        std::array<std::uint8_t,25> other{};
        assert(!ObserveGround(other.data(),5));
        observer->Span(frame.data()+11,3,cover);
        assert(field.At(1,2) && !field.At(2,2) && field.At(3,2));
        assert(field.LayerAt(1,2)==PixelLayer::Ground);
        assert(field.LayerAt(2,2)==PixelLayer::Effect);
        {
            ForegroundLayerScope scenery(PixelLayer::Scenery);
            observer->Span(frame.data()+12,1);
            assert(field.LayerAt(2,2)==PixelLayer::Scenery);
            const std::uint8_t unit[]={120,0xFD,0};
            observer->Span(frame.data()+2,3,unit,1,PixelLayer::Unit,0xFD);
            assert(field.LayerAt(2,0)==PixelLayer::Unit);
            assert(field.LayerAt(3,0)==PixelLayer::Shadow);
            assert(field.LayerAt(4,0)==PixelLayer::Ground);
        }
        observer->Span(frame.data()+12,1);
        assert(field.LayerAt(2,2)==PixelLayer::Effect);
        assert(!field.Match(frame.data(),frame.size(),5,2,2));
        field.Validate(frame.data(),frame.size(),5);
        assert(!field.MatchedRow(2)[2]);
        { GroundOcclusionScope disabled(nullptr,frame.data(),5);
          assert(!ObserveGround(frame.data(),5)); }
        assert(ObserveGround(frame.data(),5));
        observer->Span(frame.data()+5,3);
        assert(!field.At(0,1)&&!field.At(2,1)&&field.At(3,1));
        observer->Span(frame.data()+15,1,cover+1,2);
        assert(!field.At(0,3)&&!field.At(1,3)&&field.At(2,3));
    }
    assert(!ObserveGround(frame.data(),5));
    field.Reset(5,5,0,0);
    for(int y=0;y<5;++y) for(int x=0;x<5;++x) field.Write(x,y,MakeTag(120,0));
    {
        GroundOcclusionScope scope(&field,frame.data(),5,false);
        assert(SuppressOriginalShadow(frame.data(),5,true));
        assert(!SuppressOriginalShadow(frame.data(),5,false));
        assert(!SuppressOriginalShadow(frame.data(),4,true));
        const std::uint8_t unit[]={120,0xFD,0};
        ObserveGround(frame.data(),5)->Span(frame.data()+11,3,unit,1,PixelLayer::Unit,0xFD,0xFD);
        assert(field.LayerAt(1,2)==PixelLayer::Unit);
        assert(field.LayerAt(2,2)==PixelLayer::Ground && field.At(2,2));
        assert(field.LayerAt(3,2)==PixelLayer::Ground && field.At(3,2));
    }
    { GroundOcclusionScope scope(nullptr,frame.data(),5,false);
      assert(SuppressOriginalShadow(frame.data(),5,true));
      assert(!ObserveGround(frame.data(),5)); }
    assert(!SuppressOriginalShadow(frame.data(),5,true));
    field.Reset(4,4,0,0);
    field.Mark(sprite,1,0,0,1,&light,false);
    assert(field.At(0,1)==0 && field.At(1,1)!=0 && field.At(2,1)==0);
    field.Mark(sprite,1,0,0,1,nullptr,false);
    assert(field.At(1,1)==0);
    // Each material survives packing, including the darkest legal shade.
    for(unsigned material=0;material<static_cast<unsigned>(Material::Count);++material)
        for(int shade=rgbMin;shade<=rgbMax;++shade)
        {
            const auto tag=MakeTag(1,shade,static_cast<Material>(material));
            assert(tag && TagIndex(tag)==1 && TagShade(tag)==shade);
            assert(TagMaterial(tag)==static_cast<Material>(material));
        }
    assert(!SameMaterial(MakeTag(120,0,Material::Sand),MakeTag(120,0,Material::Grass)));
    assert(SameMaterial(MakeTag(120,0,Material::Sand),MakeTag(121,1,Material::Sand)));
    assert(!SameMaterial(0,0));
    // Four texels per native pixel; panning by one world pixel corresponds
    // exactly to moving four texels at native zoom.
    assert(TextureCoordinate(100,0,100,100)==400);
    assert(TextureCoordinate(100,1,100,100)==TextureCoordinate(101,0,100,100));
    assert(TextureCoordinate(100,1,200,100)==402);
    assert(TextureCoordinate(100,2,200,100)==404);
    assert(TextureStrength(50,100)==0 && TextureStrength(200,125)==100);
    assert(TileNoise(-1,37,16,1)==TileNoise(textureSize-1,37,16,1));
    assert(PebbleHeight(-1,37,32,1)==PebbleHeight(textureSize-1,37,32,1));
    TextureBank bank;
    const auto& sandTexture=bank.Get(Material::Sand);
    const auto& rockTexture=bank.Get(Material::Stone);
    const auto& grassTexture=bank.Get(Material::Grass);
    assert(sandTexture.size()==textureSize*textureSize);
    assert(&bank.Get(Material::Sand)==&sandTexture);
    bool different=false,subpixel=false,grassDifferent=false;
    for(int y=0;y<64;++y) for(int x=0;x<64;++x)
    {
        auto a=TextureBank::Sample(sandTexture,x,y);
        auto b=TextureBank::Sample(rockTexture,x,y);
        auto g=TextureBank::Sample(grassTexture,x,y);
        auto c=TextureBank::Sample(sandTexture,x+textureSize,y-textureSize);
        auto d=TextureBank::Sample(sandTexture,x+1,y);
        assert(a.light==c.light && a.tint==c.tint);
        different|=a.light!=b.light||a.tint!=b.tint;
        grassDifferent|=a.light!=g.light||a.tint!=g.tint;
        subpixel|=a.light!=d.light||a.tint!=d.tint;
    }
    assert(different && subpixel && grassDifferent);
    RGB soil={140,100,70};
    assert(ApplyMicroDetail(soil,{20,10},Material::Sand,0,false)==soil);
    assert(ApplyMicroDetail(soil,{20,10},Material::Sand,100,false)[0]>soil[0]);
    assert(ApplyMicroDetail(soil,{-20,0},Material::Sand,100,false)[0]<soil[0]);
    const RGB black={0,0,0};
    assert(ApplyMicroDetail(black,{30,20},Material::Earth,100,false)==black);
    const auto n=ApplyMicroDetail({0,140,0},{20,10},Material::Grass,100,true);
    assert(n[0]==0&&n[2]==0&&n[1]>140);
    // Edge reconstruction: preserve a straight boundary and reconstruct a
    // supported diagonal without introducing any random material noise.
    std::uint8_t rgbPal[256][3]{};
    for(int i=0;i<256;++i) for(int c=0;c<3;++c)
        rgbPal[i][c]=static_cast<std::uint8_t>(i);
    EdgePalette edge;
    edge.Prepare(rgbPal);
    assert(edge.Distance(254,120)==255 && edge.Distance(0,120)==255);
    assert(NativeSample(0,200,100,8).index==0);
    assert(NativeSample(1,200,100,8).fraction==192);
    assert(NativeSample(2,200,100,8).index==1);
    std::array<std::uint8_t,9> diagonalArt={80,160,160,80,80,160,80,80,80};
    const auto corner=Reconstruct(diagonalArt.data(),3,3,{1,250},{1,5},rgbPal,edge);
    assert(corner[0]>80 && corner[0]<160);
    std::array<std::uint8_t,9> straightArt={80,80,160,80,80,160,80,80,160};
    assert(Reconstruct(straightArt.data(),3,3,{1,250},{1,5},rgbPal,edge)[0]==80);
    diagonalArt[4]=254;
    assert(Reconstruct(diagonalArt.data(),3,3,{1,250},{1,5},rgbPal,edge)[0]==254);
    const RGB reconstructed={100,110,120}, lit={110,100,90}, raw={100,100,100};
    const RGB expected={110,110,110};
    assert(PreserveLighting(reconstructed,lit,raw)==expected);
    {
        std::array<int,257> rows{};
        for(int pass=0;pass<3;++pass)
            spellcross_render_rows::Run(static_cast<int>(rows.size()),true,[&](int first,int last){
                for(int y=first;y<last;++y) ++rows[y];
            });
        for(auto v:rows) assert(v==3);
    }
    // Legacy scaler must produce the exact V4 indexed-to-BGR result.
    {
        namespace lr=spellcross_legacy_rgb;
        lr::Scaler scaler;
        std::uint8_t paletteRGB[256][3]{};
        for(int i=0;i<256;++i) for(int c=0;c<3;++c)
            paletteRGB[i][c]=static_cast<std::uint8_t>((i*(c+3)+c*29)&255);
        for(int frame=0;frame<3;++frame)
            for(int dpi : {100,125}) for(bool smooth : {false,true})
            {
                if(dpi==100&&smooth) continue;
                constexpr int w=37,h=29;
                const int sw=(w*100+dpi-1)/dpi,sh=(h*100+dpi-1)/dpi;
                std::vector<std::uint8_t> pixels(static_cast<std::size_t>(sw)*sh);
                for(std::size_t i=0;i<pixels.size();++i)
                    pixels[i]=static_cast<std::uint8_t>((i*73+frame*17)&255);
                scaler.Prepare(pixels.data(),paletteRGB,sw,sh,w,h,dpi,smooth);
                std::array<std::uint8_t,w*3> output{};
                for(int y=0;y<h;++y)
                {
                    scaler.Write(y,output.data());
                    const auto v=lr::Sample(y,dpi,sh);
                    for(int x=0;x<w;++x)
                    {
                        const auto a=lr::Sample(x,dpi,sw);
                        for(int c=0;c<3;++c)
                        {
                            const int channel=2-c;
                            const auto color=[&](int sx,int sy) {
                                return int(paletteRGB[pixels[sy*sw+sx]][channel]);
                            };
                            int expected=color(x*100/dpi,y*100/dpi);
                            if(smooth)
                            {
                                const int top=color(a.first,v.first)*(256-a.weight)+color(a.second,v.first)*a.weight;
                                const int bottom=color(a.first,v.second)*(256-a.weight)+color(a.second,v.second)*a.weight;
                                expected=(top*(256-v.weight)+bottom*v.weight+32768)/65536;
                            }
                            assert(output[x*3+c]==expected);
                        }
                    }
                }
            }
    }
    // Native mask and cached world noise must agree with the reference.
    {
        SurfaceCache cache;
        for(int y=-67;y<80;y+=3) for(int x=-70;x<90;x+=2)
            for(bool smooth : {false,true}) assert(cache.At(x,y,smooth)==SurfaceDetail(x,y,smooth));
        GroundSurface surface;
        std::array<std::uint8_t,49> pixels{}; pixels.fill(100);
        surface.Reset(5,5,1,1);
        for(int y=1;y<=5;++y) for(int x=1;x<=5;++x) surface.Write(x,y,MakeTag(100,0));
        pixels[3*7+3]=120;
        surface.Validate(pixels.data(),pixels.size(),7);
        for(int y=0;y<5;++y) for(int x=0;x<5;++x)
            assert(surface.MatchedRow(y)[x]==surface.Match(pixels.data(),pixels.size(),7,x+1,y+1));
    }
    // Shader-style filters: exact flat colour, safe edges and normalized taps.
    {
        namespace sf=spellcross_filters;
        std::uint8_t paletteRGB[256][3]{};
        for(int i=0;i<256;++i) for(int k=0;k<3;++k) paletteRGB[i][k]=static_cast<std::uint8_t>(i);
        std::array<std::uint8_t,25> flat{}; flat.fill(100);
        sf::Image image;
        image.Prepare(flat.data(),5,5,paletteRGB,true,100);
        for(int mode=sf::Nearest;mode<=sf::LastMode;++mode)
            if(sf::Available(mode)) for(int pixel=0;pixel<15;++pixel)
            {
                const auto a=sf::MakeAxis(pixel,5,200,125,mode);
                int sum=0;
                for(int k=0;k<a.count;++k) { sum+=a.weight[k]; assert(a.index[k]>=0&&a.index[k]<5); }
                assert(sum==sf::weightScale);
                const auto c=image.Sample(a,a);
                assert(c[0]==100&&c[1]==100&&c[2]==100);
            }
        std::array<std::uint8_t,25> checker{};
        for(int y=0;y<5;++y) for(int x=0;x<5;++x) checker[y*5+x]=(x+y)%2?100:80;
        image.Prepare(checker.data(),5,5,paletteRGB,true,0);
        assert(image.At(2,2)[0]==90 && image.At(1,2)[0]==90);
        // Compare separable scanline caching against the original exact
        // per-pixel convolution with mixed colours and protected samples.
        for(int i=0;i<25;++i) checker[i]=static_cast<std::uint8_t>(30+i*7);
        checker[1]=0; checker[12]=230;
        image.Prepare(checker.data(),5,5,paletteRGB,false,0);
        sf::AxisCache axes;
        sf::Scanline scan;
        for(int mode=sf::Nearest;mode<=sf::LastMode;++mode)
        {
            if(!sf::FourTap(mode)) continue;
            for(int zoom : {75,100,175,300})
            {
                axes.Prepare(19,19,5,5,zoom,125,mode);
                scan.Reset(image,axes.x);
                for(const auto& y:axes.y)
                {
                    scan.Begin(y);
                    for(std::size_t x=0;x<axes.x.size();++x)
                        assert(scan.Sample(x,y)==image.Sample(axes.x[x],y));
                }
            }
        }
        std::array<std::uint8_t,9> cornerPixels={90,140,90,90,90,140,90,90,90};
        image.Prepare(cornerPixels.data(),3,3,paletteRGB,false,0);
        sf::Axis cornerX,cornerY;
        cornerX.nearest=1; cornerX.side=1;
        cornerY.nearest=1; cornerY.side=-1;
        assert(image.SampleScale2x(cornerX,cornerY)[0]==140);
        cornerY.side=1;
        assert(image.SampleScale2x(cornerX,cornerY)[0]==90);
        assert(!sf::Available(16));
        cornerX.phase=250; cornerY.phase=5; cornerY.side=-1;
        const auto soft=image.SampleSoftEPX(cornerX,cornerY);
        assert(soft[0]>90 && soft[0]<140);
        cornerY.phase=250; cornerY.side=1;
        assert(image.SampleSoftEPX(cornerX,cornerY)[0]==90);
        const auto triX=sf::MakeAxis(3,3,200,100,sf::Triangular);
        const auto triY=sf::MakeAxis(2,3,200,100,sf::Triangular);
        const auto triangle=image.SampleTriangle(triX,triY);
        assert(triangle[0]>=90 && triangle[0]<=140);
        assert(image.SampleCRT(triX,triY,false)==image.Sample(triX,triY));
        assert(image.SampleCRT(triX,triY,true)[0]<=image.Sample(triX,triY)[0]);
        const auto ex=sf::MakeAxis(3,3,200,100,sf::EdgeAdaptive);
        const auto ey=sf::MakeAxis(2,3,200,100,sf::EdgeAdaptive);
        const auto edgeSample=image.SampleEdgeAdaptive(ex,ey);
        assert(edgeSample[0]>=90 && edgeSample[0]<=140);
        for(int y=0;y<5;++y) for(int x=0;x<5;++x) checker[y*5+x]=(x+y)%2?100:80;
        checker[12]=230;
        image.Prepare(checker.data(),5,5,paletteRGB,true,100);
        assert(image.At(2,2)[0]==230 && !image.Filterable(2,2));
        flat.fill(100); flat[12]=120;
        image.Prepare(flat.data(),5,5,paletteRGB,false,100);
        assert(image.At(2,2)[0]>120 && image.At(2,2)[0]<=124);
        const auto native=sf::MakeAxis(2,5,100,100,sf::CubicSharp);
        assert(native.nearest==2 && image.Sample(native,native)==image.At(2,2));
        const auto a=sf::MakeAxis(1000,1,300,125,sf::RobidouxSharp);
        assert(a.index[0]==0&&a.weight[0]==sf::weightScale);
        for(int i=0;i<256;++i) { paletteRGB[i][0]=0; paletteRGB[i][2]=0; }
        image.Prepare(flat.data(),5,5,paletteRGB,true,100);
        const auto nightSample=image.Sample(sf::MakeAxis(3,5,175,125,sf::RobidouxSharp),
                                           sf::MakeAxis(4,5,175,125,sf::RobidouxSharp));
        assert(nightSample[0]==0&&nightSample[2]==0);
    }
    sprite.pop_back();
    DrawGround(sprite,1,0,buffer.data(),buffer.size(),4,0,0,palette,light);
    for(auto b:buffer) assert(b==254);
}
