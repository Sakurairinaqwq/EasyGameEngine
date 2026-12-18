#include <EGE/Services.h>
#include <stdexcept>
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}
static_assert(LUA_VERSION_RELEASE_NUM==50501, "Check the embedded Lua version and migration tests");
namespace EGE {
struct ScriptVM::Impl {
    lua_State* L=luaL_newstate();
    ~Impl(){if(L) lua_close(L);}
    static int Post(lua_State* l) {
        auto* manager=static_cast<ModuleManager*>(lua_touserdata(l,lua_upvalueindex(1)));
        auto id=luaL_checkinteger(l,1);
        size_t len=0; const char* s=luaL_optlstring(l,2,"",&len);
        if(!manager || id<0 || id>UINT32_MAX) return luaL_error(l,"invalid event target or ID");
        try { manager->AddDelayMessage({std::uint32_t(id),std::string(s,len),{}}); return 0; }
        catch(...) {}
        return luaL_error(l,"event allocation failed");
    }
    void check(int code) {
        if(code==LUA_OK) return;
        const char* msg=lua_tostring(L,-1);
        std::string detail=msg?msg:"non-string Lua error";
        lua_pop(L,1); throw std::runtime_error(detail);
    }
};
ScriptVM::ScriptVM(ModuleManager* manager):impl_(std::make_unique<Impl>()) {
    auto* L=impl_->L;
    if(!L) throw std::bad_alloc();
    for (auto lib: {luaL_Reg{"_G",luaopen_base},luaL_Reg{LUA_MATHLIBNAME,luaopen_math},
                    luaL_Reg{LUA_TABLIBNAME,luaopen_table},luaL_Reg{LUA_STRLIBNAME,luaopen_string},
                    luaL_Reg{LUA_UTF8LIBNAME,luaopen_utf8},luaL_Reg{LUA_COLIBNAME,luaopen_coroutine}}) {
        luaL_requiref(L,lib.name,lib.func,1); lua_pop(L,1);
    }
    for (const char* name:{"loadfile","dofile","load"}) {lua_pushnil(L);lua_setglobal(L,name);}
    lua_newtable(L); lua_pushlightuserdata(L,manager); lua_pushcclosure(L,Impl::Post,1);
    lua_setfield(L,-2,"post"); lua_setglobal(L,"EGE");
}
ScriptVM::~ScriptVM()=default;
void ScriptVM::Load(std::string_view source,const std::string& file) {
    auto* L=impl_->L;
    impl_->check(luaL_loadbufferx(L,source.data(),source.size(),file.c_str(),"t"));
    impl_->check(lua_pcall(L,0,0,0));
}
double ScriptVM::Call(const std::string& function,std::span<const double> args) {
    auto* L=impl_->L;
    if(function.empty() || function.contains('\0')) throw std::invalid_argument("invalid Lua function name");
    if (args.size()>128 || !lua_checkstack(L,int(args.size()+2))) throw std::length_error("Lua argument count");
    lua_getglobal(L,function.c_str());
    for(auto value:args) lua_pushnumber(L,value);
    impl_->check(lua_pcall(L,int(args.size()),1,0));
    int numeric=0; double result=lua_tonumberx(L,-1,&numeric);
    bool empty=lua_isnil(L,-1);
    lua_pop(L,1);
    if(!numeric && !empty) throw std::runtime_error("expected number or nil from "+function);
    return result;
}
}
