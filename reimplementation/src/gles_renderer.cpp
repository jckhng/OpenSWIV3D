#define GL_GLEXT_PROTOTYPES
#include <SDL_opengl.h>
#include "gles_renderer.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>

namespace swiv3d::host {
namespace {

#define GL_FUNCTIONS(X)                                                                                      \
    X(GetString)                                                                                             \
    X(GetIntegerv)                                                                                           \
    X(GetError)                                                                                              \
    X(GenTextures)                                                                                           \
    X(DeleteTextures)                                                                                        \
    X(BindTexture) X(TexImage2D) X(TexSubImage2D) X(TexParameteri) X(PixelStorei) X(ActiveTexture)           \
        X(GenFramebuffers) X(DeleteFramebuffers) X(BindFramebuffer) X(FramebufferTexture2D)                  \
            X(CheckFramebufferStatus) X(BlitFramebuffer) X(ClearBufferuiv) X(ClearColor) X(Clear)            \
                X(CreateShader) X(ShaderSource) X(CompileShader) X(GetShaderiv) X(GetShaderInfoLog)          \
                    X(DeleteShader) X(CreateProgram) X(AttachShader) X(LinkProgram) X(GetProgramiv)          \
                        X(GetProgramInfoLog) X(DeleteProgram) X(UseProgram) X(GetUniformLocation)            \
                            X(Uniform1i) X(Uniform2i) X(Uniform1iv) X(GenBuffers) X(DeleteBuffers)           \
                                X(BindBuffer) X(BufferData) X(BufferSubData)                                \
                                X(GenVertexArrays) X(DeleteVertexArrays)                                    \
                                    X(BindVertexArray) X(EnableVertexAttribArray) X(VertexAttribIPointer)    \
                                        X(VertexAttribDivisor) X(DisableVertexAttribArray)                   \
                                            X(DrawArraysInstanced) X(DrawArrays) X(Viewport) X(Disable)      \
                                                X(ReadPixels) X(Enable) X(DepthFunc)

struct Gl {
#define DECLARE(name) decltype(&gl##name) name = nullptr;
    GL_FUNCTIONS(DECLARE)
#undef DECLARE
    explicit Gl(const GlesRenderer::Resolver& resolver) {
#define LOAD(name)                                                                                                     \
    name = reinterpret_cast<decltype(name)>(resolver("gl" #name));                                                     \
    if (!name) {                                                                                                       \
        throw std::runtime_error("Missing graphics function gl" #name);                                                \
    }
        GL_FUNCTIONS(LOAD)
#undef LOAD
    }
};

const char* raster_vertex = R"GLSL(
layout(location=0) in ivec4 bounds;
layout(location=1) in ivec4 state;
layout(location=2) in ivec4 value;
layout(location=3) in ivec4 step;
layout(location=4) in ivec2 depth;
layout(location=5) in ivec2 light;
uniform ivec2 frameSize;
flat out ivec4 vBounds;
flat out ivec4 vState;
flat out ivec4 vValue;
flat out ivec4 vStep;
flat out ivec2 vDepth;
flat out ivec2 vLight;
void main() {
    ivec2 corner = ivec2(gl_VertexID & 1, gl_VertexID >> 1);
    vec2 pixel = vec2(bounds.xy + corner * bounds.zw);
    gl_Position = vec4(pixel.x * 2.0 / float(frameSize.x) - 1.0,
                       1.0 - pixel.y * 2.0 / float(frameSize.y), 0.0, 1.0);
    vBounds=bounds; vState=state; vValue=value; vStep=step; vDepth=depth; vLight=light;
}
)GLSL";

const char* raster_fragment = R"GLSL(
flat in ivec4 vBounds;
flat in ivec4 vState;
flat in ivec4 vValue;
flat in ivec4 vStep;
flat in ivec2 vDepth;
flat in ivec2 vLight;
uniform int depthEnabled;
uniform int terrainBias;
uniform highp usampler2D levelData;
uniform highp usampler2D extraData;
uniform highp usampler2D backgroundData;
uniform ivec2 frameSize;
uniform ivec2 dataWidth;
uniform ivec2 dataLength;
uniform int waterBase;
uniform int blendBase;
uniform int mipBase;
uniform int lightTable;
uniform int waterEnabled;
uniform int waterX[64];
uniform int waterY[64];
layout(location=0) out uvec4 colour;
uint levelByte(int offset) {
    if (offset < 0 || offset >= dataLength.x) { return 0u; }
    return texelFetch(levelData,ivec2(offset % dataWidth.x,offset / dataWidth.x),0).r;
}
uint sourceByte(int base,int offset) {
    if (base >= 0) { return levelByte(base + offset); }
    int address = -base - 1 + offset;
    if (address < 0 || address >= dataLength.y) { return 0u; }
    return texelFetch(extraData,ivec2(address % dataWidth.y,address / dataWidth.y),0).r;
}
uint texel(int address) {
    if (waterEnabled == 0 || address < waterBase || address >= waterBase + 4096) { return levelByte(address); }
    int offset=address-waterBase, x=offset & 63, y=offset >> 6;
    return levelByte(waterBase+4096+((y+waterY[x]) & 63)*64+((x+waterX[y]) & 63));
}
// Match filtered_texel's fixed-point coordinates and palette blends.
uint terrainMix(uint a, uint b, int weight) {
    if (weight == 0 || a == b) { return a; }
    return sourceByte(-blendBase-1,(weight-1)*65536+int(a)*256+int(b));
}
int terrainAxis(int numerator, int divisor) {
    int whole=numerator>=0 ? numerator/divisor : -1-((-1-numerator)/divisor);
    uint rest=uint(numerator)-uint(whole)*uint(divisor);
    return whole*2+(rest*2u>=uint(divisor)?1:0)-4;
}
uint terrainFetch(int bank, int level, int x, int y) {
    int size=64>>level;
    int offset=(bank*size+(y & (size-1)))*size+(x & (size-1));
    if (level == 0) { return texel(waterBase+offset); }
    int base=level==1 ? 0 : (level==2 ? 32768 : 40960);
    return sourceByte(-mipBase-1,base+offset);
}
uint terrainLinear(int u,int v,int q,int bank,int level) {
    int x=terrainAxis(u,q<<level), y=terrainAxis(v,q<<level);
    int col=x>>3, row=y>>3;
    uint a=terrainMix(terrainFetch(bank,level,col,row),terrainFetch(bank,level,col+1,row),x&7);
    uint b=terrainMix(terrainFetch(bank,level,col,row+1),terrainFetch(bank,level,col+1,row+1),x&7);
    return terrainMix(a,b,y&7);
}
void main() {
    ivec2 pixel=ivec2(gl_FragCoord.xy);
    int row=frameSize.y-1-pixel.y-vBounds.y;
    if ((vState.w & 1) != 0) { row=vBounds.w-1-row; }
    uint u=uint(vValue.x)+uint(vStep.x)*uint(row);
    int v=int(uint(vValue.y)+uint(vStep.y)*uint(row));
    int shade=int(uint(vValue.z)+uint(vStep.z)*uint(row));
    ivec2 readPixel=pixel;
    if ((vState.w & 4) != 0) { readPixel.x=pixel.x-vBounds.x+vValue.x; }
    int kind=vState.x, source=vState.y, table=vState.z;
    // Opaque terrain and textured geometry need no background fetch.
    bool blend=(kind>=4 && kind<=8) || (kind>=10 && kind<=13);
    bool keepDepth=depthEnabled!=0 && vDepth.x==0;
    uvec2 retained=(blend || keepDepth) ? texelFetch(backgroundData,readPixel,0).rg : uvec2(0u);
    uint background=retained.r;
    uint result=0u, sampleValue=0u;
    if (kind == 0) {
        int address=int(((u >> 6) & 0x1f03fu)+(uint(v) & 4032u));
        sampleValue=texel(source+0x8100+address);
        result=levelByte(table+(shade & ~255)+int(sampleValue));
    } else if (kind == 14) {
        int q=max(vValue.w+vStep.w*row,1), divisor=q*4;
        int nu=int(u),nv=v;
        int bank=clamp((source+table*row)/q,0,2047)>>6;
        if ((vState.w & 64)==0) {
            int x=nu>=0?nu/divisor:-1-((-1-nu)/divisor);
            int y=nv>=0?nv/divisor:-1-((-1-nv)/divisor);
            sampleValue=texel(waterBase+(bank<<12)+(x&63)+((y&63)<<6));
        } else {
            int lod=(vState.w & 128)!=0 && (bank!=0 || waterEnabled==0)
                ? clamp((16777216/q)*8/frameSize.x-6,0,24) : 0;
            sampleValue=terrainLinear(nu,nv,q,bank,lod>>3);
            if ((lod&7)!=0) {
                sampleValue=terrainMix(sampleValue,terrainLinear(nu,nv,q,bank,(lod>>3)+1),lod&7);
            }
        }
        result=levelByte(waterBase-0x8000+clamp(shade>>8,0,127)*256+int(sampleValue));
    } else if (kind == 1) {
        result=levelByte(source+(shade & 0xff00)+int((u >> 8) & 255u));
    } else if (kind == 2 || kind == 3) {
        int address=kind == 2 ? int(((u >> 16) & 0x3f00u)|((u >> 8) & 63u)) :
                              ((v >> 8) & 63)*256+int((u >> 8) & 63u);
        sampleValue=texel(source+address);
        if ((vState.w & 2) != 0 && sampleValue == 0u) { discard; }
        result=levelByte(table+clamp(shade >> 8,0,127)*256+int(sampleValue));
    } else if (kind == 4 || kind == 5) {
        uint coordinates=(u & 0xffff0000u)|((u << 5) & 65535u);
        sampleValue=sourceByte(source,int((coordinates >> 10) & 4095u));
        result=levelByte(table+int(sampleValue)*256+int(background));
    } else if (kind == 6) {
        sampleValue=levelByte(source+((v >> 8) & 255)*256+int((u >> 8) & 255u));
        result=levelByte(table+int(sampleValue)*256+int(background));
    } else if (kind == 7 || kind == 8) {
        int address=kind == 8 ? int(u >> 8)+(v >> 8)*64 : int(u)+v*35/vValue.w;
        sampleValue=sourceByte(source,address);
        result=levelByte(table+int(sampleValue)*256+int(background));
    } else if (kind == 9) { result=uint(source); }
    else if (kind == 10) { result=levelByte(table+source*256+int(background)); }
    if (kind == 12 || kind == 13) {
        const int scale=256;
        ivec2 screen=ivec2(pixel.x,frameSize.y-1-pixel.y);
        if ((vState.w & 8) != 0 && (screen.x<vValue.x || screen.y<vValue.y || screen.x>=vStep.x || screen.y>=vStep.y)) { discard; }
        int z=clamp(vDepth.x >> 8,1,65535);
        if (retained.g != 0u && z>int(retained.g)+4) { discard; }
        int opacity=vValue.z;
        if (kind == 13) {
            int dx=((screen.x-vBounds.x)*2+1-vBounds.z)*scale/vBounds.z;
            int dy=((screen.y-vBounds.y)*2+1-vBounds.w)*scale/vBounds.w;
            if (vValue.w == 2) {
                int radius=dx*dx+dy*dy;
                if (radius>=scale*scale) { discard; }
                opacity=opacity*(scale*scale-radius)/(scale*scale);
            } else {
                int a=(dx*vStep.z+dy*vStep.w)/scale;
                int b=(dy*vStep.z-dx*vStep.w)/scale;
                if (abs(a)>table || abs(b)>(source >> 8)) { discard; }
            }
        }
        const int bayer[16]=int[16](0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5);
        if (opacity==0 || (kind==13 && vValue.w!=2 && opacity<=bayer[(screen.y&3)*4+(screen.x&3)])) { discard; }
        if (kind == 12) {
            int u=(screen.x-vBounds.x)*64/vBounds.z;
            int v=(screen.y-vBounds.y)*64/vBounds.w;
            sampleValue=sourceByte(source,v*64+u);
            uint mask=sampleValue<64u ? 31u : 15u;
            uint alpha=(sampleValue & mask)*uint(opacity)/16u;
            if (alpha==0u) { discard; }
            sampleValue=(sampleValue & ~mask)+alpha;
            result=levelByte(table+int(sampleValue)*256+int(background));
        } else if (vValue.w==2) { result=sourceByte(table,opacity*256+int(background)); }
        else { result=uint(source & 255); }
    }
    if ((vState.w & 16) != 0) {
        int light=clamp((vLight.x+vLight.y*row+384)/768,0,16);
        result=sourceByte(-lightTable-1,light*256+int(result));
    }
    // The visibility buffer is independent of the optional fog/effects depth output.
    gl_FragDepth = 1.0;
    if ((vState.w & 32) != 0) {
        int z = kind == 14 ? (16777216/max(vValue.w+vStep.w*row,1)+terrainBias)*256
                           : vValue.w+vStep.w*row;
        gl_FragDepth = float(clamp(z,1,16777215)) / 16777216.0;
    }
    uint depth=0u;
    if (depthEnabled != 0) {
        depth=retained.g;
        bool transparent=(kind==4 && sampleValue==0u) || ((kind==5 || kind==7 || kind==8) && (sampleValue & (sampleValue<64u ? 31u : 15u))==0u);
        if (vDepth.x != 0 && !transparent) {
            depth=kind==14?uint(clamp(16777216/max(vValue.w+vStep.w*row,1),1,65535)):uint(clamp((vDepth.x+vDepth.y*row) >> 8,1,65535));
        }
    }
    if (kind == 11) {
        int level=0, z=int(depth);
        if (z >= vValue.w) { level=16; }
        else if (z > shade) {
            const int bayer[16]=int[16](0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5);
            int t=(z-shade)*256/(vValue.w-shade);
            int eased=t*t*(768-2*t)/65536;
            level=(eased+bayer[((frameSize.y-1-pixel.y)&3)*4+(pixel.x&3)])/16;
        }
        result=sourceByte(table,level*256+int(background));
    }
    colour=uvec4(result,depth,0u,1u);
}
)GLSL";

const char* present_vertex = R"GLSL(
out vec2 uv;
void main() {
    uv=vec2(gl_VertexID & 1,gl_VertexID >> 1);
    gl_Position=vec4(uv*2.0-1.0,0.0,1.0);
}
)GLSL";
const char* present_fragment = R"GLSL(
in vec2 uv;
uniform highp usampler2D indices;
uniform sampler2D palette;
uniform ivec2 frameSize;
out vec4 colour;
void main() {
    ivec2 pixel=min(ivec2(uv*vec2(frameSize)),frameSize-ivec2(1));
    uint index=texelFetch(indices,pixel,0).r;
    colour=texelFetch(palette,ivec2(int(index),0),0);
}
)GLSL";

}

class GlesRenderer::Impl {
public:
    Impl(Resolver resolver, GlProfile profile) : gl_(resolver) {
        GLint major = 0;
        gl_.GetIntegerv(GL_MAJOR_VERSION, &major);
        if (major < 3) {
            throw std::runtime_error("The GPU renderer requires OpenGL ES 3.0 or desktop OpenGL 3.3");
        }
        const auto prefix = profile == GlProfile::embedded
                                ? "#version 300 es\nprecision highp float;\nprecision highp int;\n"
                                : "#version 330 core\n#define highp\n";
        try {
            raster_program_ = program(prefix, raster_vertex, raster_fragment);
            raster_.terrain_bias = gl_.GetUniformLocation(raster_program_, "terrainBias");
            raster_.frame_size = gl_.GetUniformLocation(raster_program_, "frameSize");
            raster_.data_width = gl_.GetUniformLocation(raster_program_, "dataWidth");
            raster_.data_length = gl_.GetUniformLocation(raster_program_, "dataLength");
            raster_.level_data = gl_.GetUniformLocation(raster_program_, "levelData");
            raster_.extra_data = gl_.GetUniformLocation(raster_program_, "extraData");
            raster_.background_data = gl_.GetUniformLocation(raster_program_, "backgroundData");
            raster_.water_base = gl_.GetUniformLocation(raster_program_, "waterBase");
            raster_.blend_base = gl_.GetUniformLocation(raster_program_, "blendBase");
            raster_.mip_base = gl_.GetUniformLocation(raster_program_, "mipBase");
            raster_.light_table = gl_.GetUniformLocation(raster_program_, "lightTable");
            raster_.water_enabled = gl_.GetUniformLocation(raster_program_, "waterEnabled");
            raster_.depth_enabled = gl_.GetUniformLocation(raster_program_, "depthEnabled");
            raster_.water_x = gl_.GetUniformLocation(raster_program_, "waterX");
            raster_.water_y = gl_.GetUniformLocation(raster_program_, "waterY");
            present_program_ = program(prefix, present_vertex, present_fragment);
            present_.indices = gl_.GetUniformLocation(present_program_, "indices");
            present_.palette = gl_.GetUniformLocation(present_program_, "palette");
            present_.frame_size = gl_.GetUniformLocation(present_program_, "frameSize");
            gl_.GenVertexArrays(1, &vao_);
            gl_.GenBuffers(1, &buffer_);
            gl_.GenBuffers(1, &depth_buffer_);
            gl_.GenBuffers(1, &light_buffer_);
            gl_.GenTextures(static_cast<GLsizei>(textures_.size()), textures_.data());
            gl_.GenFramebuffers(2, framebuffers_.data());
            gl_.BindVertexArray(vao_);
            gl_.BindBuffer(GL_ARRAY_BUFFER, buffer_);
            for (GLuint attribute = 0; attribute < 4; ++attribute) {
                gl_.EnableVertexAttribArray(attribute);
                gl_.VertexAttribDivisor(attribute, 1);
            }
            gl_.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
            gl_.Disable(GL_BLEND);
            gl_.Disable(GL_DEPTH_TEST);
            gl_.Disable(GL_DITHER);
            gl_.Disable(GL_SCISSOR_TEST);
        } catch (...) {
            release();
            throw;
        }
    }

    ~Impl() { release(); }

    void render(const MissionFrame& frame) {
        // Read the previous submission's error after the swap. A synchronous
        // query after drawing can stall the CPU until the driver drains its queue.
        const auto error = gl_.GetError();
        if (error != GL_NO_ERROR) {
            throw std::runtime_error("GPU raster error " + std::to_string(error));
        }
        resize(frame.size, frame.raster && frame.raster->depth_mode() == detail::RasterDepthMode::camera);
        std::array<std::uint8_t, 256 * 4> palette{};
        for (unsigned index = 0; index < 256; ++index) {
            for (unsigned channel = 0; channel < 3; ++channel) {
                const auto value = frame.palette[index * 3 + channel];
                palette[index * 4 + channel] = static_cast<std::uint8_t>((value << 2) | (value >> 4));
            }
            palette[index * 4 + 3] = 255;
        }
        bind_texture(3, textures_[palette_texture]);
        gl_.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, palette.data());
        if (!frame.raster) {
            if (frame.pixels.size() != static_cast<std::size_t>(size_.width) * size_.height) {
                throw std::runtime_error("Invalid software frame passed to GPU presenter");
            }
            staging_.resize(frame.pixels.size());
            for (int row = 0; row < size_.height; ++row) {
                std::copy_n(frame.pixels.begin() + static_cast<std::size_t>(row) * size_.width, size_.width,
                            staging_.begin() + static_cast<std::size_t>(size_.height - 1 - row) * size_.width);
            }
            bind_texture(0, textures_[index_texture]);
            gl_.TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, size_.width, size_.height, GL_RED_INTEGER, GL_UNSIGNED_BYTE,
                              staging_.data());
            return;
        }
        frame.raster->finish();
        const auto& scene = *frame.raster;
        if (assets_ != scene.assets()) {
            assets_ = scene.assets();
            level_width_ = upload(textures_[level_texture], assets_->level);
            extra_width_ = upload(textures_[extra_texture], assets_->extra);
        }
        gl_.BindFramebuffer(GL_FRAMEBUFFER, framebuffers_[0]);
        gl_.Viewport(0, 0, size_.width, size_.height);
        const GLuint clear[]{0, 0, 0, 0};
        gl_.ClearBufferuiv(GL_COLOR, 0, clear);
        gl_.Clear(GL_DEPTH_BUFFER_BIT);
        gl_.DepthFunc(GL_LEQUAL);
        gl_.UseProgram(raster_program_);
        gl_.Uniform1i(raster_.terrain_bias, detail::terrain_depth_bias);
        gl_.Uniform2i(raster_.frame_size, size_.width, size_.height);
        gl_.Uniform2i(raster_.data_width, level_width_, extra_width_);
        gl_.Uniform2i(raster_.data_length, static_cast<int>(assets_->level.size()),
                      static_cast<int>(assets_->extra.size()));
        gl_.Uniform1i(raster_.level_data, 0);
        gl_.Uniform1i(raster_.extra_data, 1);
        gl_.Uniform1i(raster_.background_data, 2);
        gl_.Uniform1i(raster_.water_base, assets_->water);
        gl_.Uniform1i(raster_.blend_base, assets_->terrain_blends);
        gl_.Uniform1i(raster_.mip_base, assets_->terrain_mips);
        gl_.Uniform1i(raster_.light_table, assets_->lighting);
        gl_.Uniform1i(raster_.water_enabled, scene.water ? 1 : 0);
        gl_.Uniform1i(raster_.depth_enabled, depth_enabled_ ? 1 : 0);
        gl_.Uniform1iv(raster_.water_x, 64, scene.water_x.data());
        gl_.Uniform1iv(raster_.water_y, 64, scene.water_y.data());
        bind_texture(0, textures_[level_texture]);
        bind_texture(1, textures_[extra_texture]);
        bind_texture(2, textures_[background_texture]);
        gl_.BindVertexArray(vao_);
        gl_.BindBuffer(GL_ARRAY_BUFFER, buffer_);
        stream(scene.spans(), spans_capacity_);
        if (depth_enabled_) {
            gl_.EnableVertexAttribArray(4);
            gl_.VertexAttribDivisor(4, 1);
            gl_.BindBuffer(GL_ARRAY_BUFFER, depth_buffer_);
            stream(scene.depths(), depths_capacity_);
        } else {
            gl_.DisableVertexAttribArray(4);
        }
        if (!scene.lights().empty()) {
            gl_.EnableVertexAttribArray(5);
            gl_.VertexAttribDivisor(5, 1);
            gl_.BindBuffer(GL_ARRAY_BUFFER, light_buffer_);
            stream(scene.lights(), lights_capacity_);
        } else {
            gl_.DisableVertexAttribArray(5);
        }
        bool testing = false;
        for (const auto& batch : scene.batches()) {
            const bool visible = (scene.spans()[batch.first].flags & detail::raster_depth_test) != 0;
            if (testing != visible) {
                testing = visible;
                if (testing) {
                    gl_.Enable(GL_DEPTH_TEST);
                } else {
                    gl_.Disable(GL_DEPTH_TEST);
                }
            }
            if (batch.background) {
                const auto& r = batch.bounds;
                const int bottom = size_.height - r.y - r.height, top = size_.height - r.y;
                gl_.BindFramebuffer(GL_READ_FRAMEBUFFER, framebuffers_[0]);
                gl_.BindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffers_[1]);
                gl_.BlitFramebuffer(r.x, bottom, r.x + r.width, top, r.x, bottom, r.x + r.width, top,
                                    GL_COLOR_BUFFER_BIT, GL_NEAREST);
                gl_.BindFramebuffer(GL_FRAMEBUFFER, framebuffers_[0]);
            }
            if (!scene.lights().empty()) {
                gl_.BindBuffer(GL_ARRAY_BUFFER, light_buffer_);
                gl_.VertexAttribIPointer(
                    5, 2, GL_INT, sizeof(detail::RasterLight),
                    reinterpret_cast<const void*>(batch.first * sizeof(detail::RasterLight)));
            }
            if (depth_enabled_) {
                gl_.BindBuffer(GL_ARRAY_BUFFER, depth_buffer_);
                const auto offset = batch.first * sizeof(detail::RasterDepth);
                gl_.VertexAttribIPointer(4, 2, GL_INT, sizeof(detail::RasterDepth),
                                         reinterpret_cast<const void*>(offset));
            }
            gl_.BindBuffer(GL_ARRAY_BUFFER, buffer_);
            for (GLuint attribute = 0; attribute < 4; ++attribute) {
                const auto offset = batch.first * sizeof(detail::RasterSpan) + attribute * 4 * sizeof(std::int32_t);
                gl_.VertexAttribIPointer(attribute, 4, GL_INT, sizeof(detail::RasterSpan),
                                         reinterpret_cast<const void*>(offset));
            }
            gl_.DrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(batch.count));
        }
        if (testing) {
            gl_.Disable(GL_DEPTH_TEST);
        }
    }

    void present(int width, int height, DisplayScaling scaling) {
        gl_.BindFramebuffer(GL_FRAMEBUFFER, 0);
        gl_.Viewport(0, 0, width, height);
        gl_.ClearColor(0, 0, 0, 1);
        gl_.Clear(GL_COLOR_BUFFER_BIT);
        const auto view = display_viewport(size_, width, height, scaling);
        gl_.Viewport(view.x, view.y, view.width, view.height);
        gl_.UseProgram(present_program_);
        bind_texture(0, textures_[index_texture]);
        bind_texture(1, textures_[palette_texture]);
        gl_.Uniform1i(present_.indices, 0);
        gl_.Uniform1i(present_.palette, 1);
        gl_.Uniform2i(present_.frame_size, size_.width, size_.height);
        gl_.BindVertexArray(vao_);
        gl_.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    std::vector<std::uint8_t> pixels() const {
        std::vector<GLuint> rgba(static_cast<std::size_t>(size_.width) * size_.height * 4);
        gl_.BindFramebuffer(GL_FRAMEBUFFER, framebuffers_[0]);
        gl_.ReadPixels(0, 0, size_.width, size_.height, GL_RGBA_INTEGER, GL_UNSIGNED_INT, rgba.data());
        if (gl_.GetError() != GL_NO_ERROR) {
            throw std::runtime_error("GPU readback failed");
        }
        std::vector<std::uint8_t> result(static_cast<std::size_t>(size_.width) * size_.height);
        for (int row = 0; row < size_.height; ++row) {
            for (int x = 0; x < size_.width; ++x) {
                result[static_cast<std::size_t>(row) * size_.width + x] = static_cast<std::uint8_t>(
                    rgba[(static_cast<std::size_t>(size_.height - 1 - row) * size_.width + x) * 4]);
            }
        }
        return result;
    }

    std::vector<std::uint16_t> depth() const {
        if (!depth_enabled_) {
            return {};
        }
        gl_.BindFramebuffer(GL_FRAMEBUFFER, framebuffers_[0]);
        std::vector<GLuint> rgba(static_cast<std::size_t>(size_.width) * size_.height * 4);
        gl_.ReadPixels(0, 0, size_.width, size_.height, GL_RGBA_INTEGER, GL_UNSIGNED_INT, rgba.data());
        if (gl_.GetError() != GL_NO_ERROR) {
            throw std::runtime_error("GPU depth readback failed");
        }
        std::vector<std::uint16_t> result(static_cast<std::size_t>(size_.width) * size_.height);
        for (int y = 0; y < size_.height; ++y) {
            for (int x = 0; x < size_.width; ++x) {
                result[static_cast<std::size_t>(y) * size_.width + x] = static_cast<std::uint16_t>(
                    rgba[(static_cast<std::size_t>(size_.height - 1 - y) * size_.width + x) * 4 + 1]);
            }
        }
        return result;
    }
    std::string driver() const {
        const auto string = [&](GLenum name) {
            const auto value = gl_.GetString(name);
            return value ? reinterpret_cast<const char*>(value) : "unknown";
        };
        return std::string(string(GL_RENDERER)) + " / " + string(GL_VERSION);
    }

private:
    enum Texture : unsigned {
        index_texture,
        background_texture,
        level_texture,
        extra_texture,
        palette_texture,
        visibility_texture,
        texture_count
    };

    void release() {
        gl_.DeleteFramebuffers(2, framebuffers_.data());
        gl_.DeleteTextures(static_cast<GLsizei>(textures_.size()), textures_.data());
        if (light_buffer_) {
            gl_.DeleteBuffers(1, &light_buffer_);
        }
        if (depth_buffer_) {
            gl_.DeleteBuffers(1, &depth_buffer_);
        }
        if (buffer_) {
            gl_.DeleteBuffers(1, &buffer_);
        }
        if (vao_) {
            gl_.DeleteVertexArrays(1, &vao_);
        }
        if (raster_program_) {
            gl_.DeleteProgram(raster_program_);
        }
        if (present_program_) {
            gl_.DeleteProgram(present_program_);
        }
    }

    GLuint shader(GLenum type, const std::string& source) {
        const GLuint object = gl_.CreateShader(type);
        const char* data = source.c_str();
        gl_.ShaderSource(object, 1, &data, nullptr);
        gl_.CompileShader(object);
        GLint valid = 0;
        gl_.GetShaderiv(object, GL_COMPILE_STATUS, &valid);
        if (valid) {
            return object;
        }
        std::string message(8192, '\0');
        gl_.GetShaderInfoLog(object, static_cast<GLsizei>(message.size()), nullptr, message.data());
        gl_.DeleteShader(object);
        throw std::runtime_error("GPU shader compilation failed " + std::string(message.c_str()));
    }

    GLuint program(const std::string& prefix, const char* vertex, const char* fragment) {
        const auto vs = shader(GL_VERTEX_SHADER, prefix + vertex);
        GLuint fs = 0, result = 0;
        try {
            fs = shader(GL_FRAGMENT_SHADER, prefix + fragment);
            result = gl_.CreateProgram();
            gl_.AttachShader(result, vs);
            gl_.AttachShader(result, fs);
            gl_.LinkProgram(result);
            GLint valid = 0;
            gl_.GetProgramiv(result, GL_LINK_STATUS, &valid);
            if (!valid) {
                std::string message(8192, '\0');
                gl_.GetProgramInfoLog(result, static_cast<GLsizei>(message.size()), nullptr, message.data());
                throw std::runtime_error("GPU shader link failed " + std::string(message.c_str()));
            }
        } catch (...) {
            gl_.DeleteShader(vs);
            if (fs) {
                gl_.DeleteShader(fs);
            }
            if (result) {
                gl_.DeleteProgram(result);
            }
            throw;
        }
        gl_.DeleteShader(vs);
        gl_.DeleteShader(fs);
        return result;
    }

    void bind_texture(unsigned unit, GLuint texture) {
        gl_.ActiveTexture(GL_TEXTURE0 + unit);
        gl_.BindTexture(GL_TEXTURE_2D, texture);
        gl_.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl_.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        gl_.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl_.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    template<class T>
    void stream(const std::vector<T>& items, std::size_t& capacity) {
        const auto bytes = items.size() * sizeof(T);
        if (bytes > capacity) {
            // Keep capacity across frames as the visible span count fluctuates.
            constexpr std::size_t block = 64 * 1024;
            capacity = (bytes + block - 1) / block * block;
            gl_.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(capacity), nullptr, GL_STREAM_DRAW);
        }
        if (bytes != 0) {
            gl_.BufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(bytes), items.data());
        }
    }

    int upload(GLuint texture, const std::vector<std::uint8_t>& bytes) {
        GLint maximum = 0;
        gl_.GetIntegerv(GL_MAX_TEXTURE_SIZE, &maximum);
        int width = std::min(maximum, 1024);
        if ((bytes.size() + width - 1) / width > static_cast<std::size_t>(maximum)) {
            width = maximum;
        }
        const auto height = std::max<std::size_t>(1, (bytes.size() + width - 1) / width);
        if (height > static_cast<std::size_t>(maximum)) {
            throw std::runtime_error("Game atlas exceeds GPU texture limits");
        }
        std::vector<std::uint8_t> padded(width * height);
        std::copy(bytes.begin(), bytes.end(), padded.begin());
        bind_texture(0, texture);
        gl_.TexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, width, static_cast<GLsizei>(height), 0, GL_RED_INTEGER,
                       GL_UNSIGNED_BYTE, padded.data());
        return width;
    }

    void resize(FrameSize size, bool depth) {
        if (size.width == size_.width && size.height == size_.height && depth == depth_enabled_) {
            return;
        }
        if (size.width <= 0 || size.height <= 0) {
            throw std::runtime_error("Invalid GPU frame size");
        }
        size_ = size;
        depth_enabled_ = depth;
        for (unsigned index = 0; index < 2; ++index) {
            bind_texture(0, textures_[index]);
            gl_.TexImage2D(GL_TEXTURE_2D, 0, depth ? GL_RG16UI : GL_R8UI, size.width, size.height, 0,
                           depth ? GL_RG_INTEGER : GL_RED_INTEGER,
                           depth ? GL_UNSIGNED_SHORT : GL_UNSIGNED_BYTE, nullptr);
            gl_.BindFramebuffer(GL_FRAMEBUFFER, framebuffers_[index]);
            gl_.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures_[index], 0);
            if (index == index_texture) {
                bind_texture(0, textures_[visibility_texture]);
                gl_.TexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, size.width, size.height, 0,
                               GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
                gl_.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D,
                                         textures_[visibility_texture], 0);
            }
            if (gl_.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                throw std::runtime_error("GPU lacks an indexed framebuffer format");
            }
        }
    }

    struct RasterUniforms {
        GLint terrain_bias;
        GLint frame_size;
        GLint data_width;
        GLint data_length;
        GLint level_data;
        GLint extra_data;
        GLint background_data;
        GLint water_base;
        GLint blend_base;
        GLint mip_base;
        GLint light_table;
        GLint water_enabled;
        GLint depth_enabled;
        GLint water_x;
        GLint water_y;
    } raster_{};
    struct PresentUniforms {
        GLint indices;
        GLint palette;
        GLint frame_size;
    } present_{};

    Gl gl_;
    GLuint raster_program_ = 0, present_program_ = 0, vao_ = 0, buffer_ = 0;
    std::array<GLuint, texture_count> textures_{};
    std::array<GLuint, 2> framebuffers_{};
    FrameSize size_{0, 0};
    bool depth_enabled_ = false;
    GLuint depth_buffer_ = 0, light_buffer_ = 0;
    std::shared_ptr<const detail::RasterAssets> assets_;
    std::size_t spans_capacity_ = 0, depths_capacity_ = 0, lights_capacity_ = 0;
    int level_width_ = 1, extra_width_ = 1;
    std::vector<std::uint8_t> staging_;
};

GlesRenderer::GlesRenderer(Resolver resolver, GlProfile profile)
    : impl_(std::make_unique<Impl>(std::move(resolver), profile)) {}
GlesRenderer::~GlesRenderer() = default;
void GlesRenderer::render(const MissionFrame& frame) {
    impl_->render(frame);
}
void GlesRenderer::present(int width, int height, DisplayScaling scaling) {
    impl_->present(width, height, scaling);
}
std::vector<std::uint8_t> GlesRenderer::pixels() const {
    return impl_->pixels();
}
std::vector<std::uint16_t> GlesRenderer::depth() const {
    return impl_->depth();
}
std::string GlesRenderer::driver() const {
    return impl_->driver();
}

}
