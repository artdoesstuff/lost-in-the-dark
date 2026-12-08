#pragma once
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <cmath>
#include <array>

namespace litd {

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    float length() const { return std::sqrt(x * x + y * y + z * z); }
    Vec3 normalized() const {
        float l = length();
        return l > 1e-6f ? Vec3{x / l, y / l, z / l} : Vec3{0.0f, 1.0f, 0.0f};
    }
};

inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

struct Mat4 {
    std::array<float, 16> m{};

    static Mat4 identity() {
        Mat4 r;
        r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
        return r;
    }

    static Mat4 perspective(float fovYRad, float aspect, float nearZ, float farZ) {
        Mat4 r{};
        float f = 1.0f / std::tan(fovYRad * 0.5f);
        r.m[0]  = f / aspect;
        r.m[5]  = f;
        r.m[10] = (farZ + nearZ) / (nearZ - farZ);
        r.m[11] = -1.0f;
        r.m[14] = (2.0f * farZ * nearZ) / (nearZ - farZ);
        return r;
    }

    static Mat4 lookAt(Vec3 eye, Vec3 center, Vec3 up) {
        Vec3 f = (center - eye).normalized();
        Vec3 s = cross(f, up).normalized();
        Vec3 u = cross(s, f);
        Mat4 r = identity();
        r.m[0] = s.x;  r.m[4] = s.y;  r.m[8]  = s.z;  r.m[12] = -dot(s, eye);
        r.m[1] = u.x;  r.m[5] = u.y;  r.m[9]  = u.z;  r.m[13] = -dot(u, eye);
        r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z; r.m[14] =  dot(f, eye);
        return r;
    }
};

inline Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k)
                sum += a.m[k * 4 + row] * b.m[col * 4 + k];
            r.m[col * 4 + row] = sum;
        }
    }
    return r;
}

// Self-contained OpenGL 3.3 Core function table loaded via SDL_GL_GetProcAddress
struct GL {
    PFNGLCREATESHADERPROC            CreateShader            = nullptr;
    PFNGLSHADERSOURCEPROC            ShaderSource            = nullptr;
    PFNGLCOMPILESHADERPROC           CompileShader           = nullptr;
    PFNGLGETSHADERIVPROC             GetShaderiv             = nullptr;
    PFNGLGETSHADERINFOLOGPROC        GetShaderInfoLog        = nullptr;
    PFNGLDELETESHADERPROC            DeleteShader            = nullptr;
    PFNGLCREATEPROGRAMPROC           CreateProgram           = nullptr;
    PFNGLATTACHSHADERPROC            AttachShader            = nullptr;
    PFNGLLINKPROGRAMPROC             LinkProgram             = nullptr;
    PFNGLGETPROGRAMIVPROC            GetProgramiv            = nullptr;
    PFNGLGETPROGRAMINFOLOGPROC       GetProgramInfoLog       = nullptr;
    PFNGLUSEPROGRAMPROC              UseProgram              = nullptr;
    PFNGLDELETEPROGRAMPROC           DeleteProgram           = nullptr;
    PFNGLGETUNIFORMLOCATIONPROC      GetUniformLocation      = nullptr;
    PFNGLUNIFORM1IPROC               Uniform1i               = nullptr;
    PFNGLUNIFORM1FPROC               Uniform1f               = nullptr;
    PFNGLUNIFORM3FPROC               Uniform3f               = nullptr;
    PFNGLUNIFORM3FVPROC              Uniform3fv              = nullptr;
    PFNGLUNIFORM4FPROC               Uniform4f               = nullptr;
    PFNGLUNIFORMMATRIX4FVPROC        UniformMatrix4fv        = nullptr;
    PFNGLGENVERTEXARRAYSPROC         GenVertexArrays         = nullptr;
    PFNGLBINDVERTEXARRAYPROC         BindVertexArray         = nullptr;
    PFNGLDELETEVERTEXARRAYSPROC      DeleteVertexArrays      = nullptr;
    PFNGLGENBUFFERSPROC              GenBuffers              = nullptr;
    PFNGLBINDBUFFERPROC              BindBuffer              = nullptr;
    PFNGLBUFFERDATAPROC              BufferData              = nullptr;
    PFNGLDELETEBUFFERSPROC           DeleteBuffers           = nullptr;
    PFNGLENABLEVERTEXATTRIBARRAYPROC EnableVertexAttribArray = nullptr;
    PFNGLVERTEXATTRIBPOINTERPROC     VertexAttribPointer     = nullptr;
    PFNGLACTIVETEXTUREPROC           ActiveTexture           = nullptr;
    PFNGLGENFRAMEBUFFERSPROC         GenFramebuffers         = nullptr;
    PFNGLBINDFRAMEBUFFERPROC         BindFramebuffer         = nullptr;
    PFNGLFRAMEBUFFERTEXTURE2DPROC    FramebufferTexture2D    = nullptr;
    PFNGLCHECKFRAMEBUFFERSTATUSPROC  CheckFramebufferStatus  = nullptr;
    PFNGLDELETEFRAMEBUFFERSPROC      DeleteFramebuffers      = nullptr;
    PFNGLGENRENDERBUFFERSPROC        GenRenderbuffers        = nullptr;
    PFNGLBINDRENDERBUFFERPROC        BindRenderbuffer        = nullptr;
    PFNGLRENDERBUFFERSTORAGEPROC     RenderbufferStorage     = nullptr;
    PFNGLFRAMEBUFFERRENDERBUFFERPROC FramebufferRenderbuffer = nullptr;
    PFNGLDELETERENDERBUFFERSPROC     DeleteRenderbuffers     = nullptr;

    template <typename T>
    static bool load(T& fn, const char* name) {
        fn = reinterpret_cast<T>(SDL_GL_GetProcAddress(name));
        return fn != nullptr;
    }

    bool init() {
        return load(CreateShader,            "glCreateShader")
            && load(ShaderSource,            "glShaderSource")
            && load(CompileShader,           "glCompileShader")
            && load(GetShaderiv,             "glGetShaderiv")
            && load(GetShaderInfoLog,        "glGetShaderInfoLog")
            && load(DeleteShader,            "glDeleteShader")
            && load(CreateProgram,           "glCreateProgram")
            && load(AttachShader,            "glAttachShader")
            && load(LinkProgram,             "glLinkProgram")
            && load(GetProgramiv,            "glGetProgramiv")
            && load(GetProgramInfoLog,       "glGetProgramInfoLog")
            && load(UseProgram,              "glUseProgram")
            && load(DeleteProgram,           "glDeleteProgram")
            && load(GetUniformLocation,      "glGetUniformLocation")
            && load(Uniform1i,               "glUniform1i")
            && load(Uniform1f,               "glUniform1f")
            && load(Uniform3f,               "glUniform3f")
            && load(Uniform3fv,              "glUniform3fv")
            && load(Uniform4f,               "glUniform4f")
            && load(UniformMatrix4fv,        "glUniformMatrix4fv")
            && load(GenVertexArrays,         "glGenVertexArrays")
            && load(BindVertexArray,         "glBindVertexArray")
            && load(DeleteVertexArrays,      "glDeleteVertexArrays")
            && load(GenBuffers,              "glGenBuffers")
            && load(BindBuffer,              "glBindBuffer")
            && load(BufferData,              "glBufferData")
            && load(DeleteBuffers,           "glDeleteBuffers")
            && load(EnableVertexAttribArray, "glEnableVertexAttribArray")
            && load(VertexAttribPointer,     "glVertexAttribPointer")
            && load(ActiveTexture,           "glActiveTexture")
            && load(GenFramebuffers,         "glGenFramebuffers")
            && load(BindFramebuffer,         "glBindFramebuffer")
            && load(FramebufferTexture2D,    "glFramebufferTexture2D")
            && load(CheckFramebufferStatus,  "glCheckFramebufferStatus")
            && load(DeleteFramebuffers,      "glDeleteFramebuffers")
            && load(GenRenderbuffers,        "glGenRenderbuffers")
            && load(BindRenderbuffer,        "glBindRenderbuffer")
            && load(RenderbufferStorage,     "glRenderbufferStorage")
            && load(FramebufferRenderbuffer, "glFramebufferRenderbuffer")
            && load(DeleteRenderbuffers,     "glDeleteRenderbuffers");
    }

    GLuint compileProgram(const char* vsSrc, const char* fsSrc, const char* tag) const {
        auto compile = [&](GLenum type, const char* src) -> GLuint {
            GLuint s = CreateShader(type);
            ShaderSource(s, 1, &src, nullptr);
            CompileShader(s);
            GLint ok = 0;
            GetShaderiv(s, GL_COMPILE_STATUS, &ok);
            if (!ok) {
                char log[1024];
                GetShaderInfoLog(s, sizeof(log), nullptr, log);
                SDL_Log("[%s] Shader compile error:\n%s", tag, log);
                DeleteShader(s);
                return 0;
            }
            return s;
        };
        GLuint vs = compile(GL_VERTEX_SHADER, vsSrc);
        GLuint fs = compile(GL_FRAGMENT_SHADER, fsSrc);
        if (!vs || !fs) return 0;
        GLuint p = CreateProgram();
        AttachShader(p, vs);
        AttachShader(p, fs);
        LinkProgram(p);
        DeleteShader(vs);
        DeleteShader(fs);
        GLint linked = 0;
        GetProgramiv(p, GL_LINK_STATUS, &linked);
        if (!linked) {
            char log[1024];
            GetProgramInfoLog(p, sizeof(log), nullptr, log);
            SDL_Log("[%s] Program link error:\n%s", tag, log);
            DeleteProgram(p);
            return 0;
        }
        return p;
    }
};

} // namespace litd
