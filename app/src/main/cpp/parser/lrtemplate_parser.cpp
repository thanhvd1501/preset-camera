#include "lightroom_params.h"


namespace presetcam {
namespace {
enum class Kind { word, string, open, close, equals, separator, end, invalid };
struct Token { Kind kind; std::string text{}; };
class Reader {
    std::string_view input;
    Token token{};
    bool settings{};
    Token next() {
        for (;;) {
            auto start=input.find_first_not_of(" \r\n\t");
            if (start==input.npos) return {Kind::end};
            input.remove_prefix(start);
            if (!input.starts_with("--")) break;
            input.remove_prefix(input.find('\n')==input.npos ? input.size() : input.find('\n'));
        }
        char c=input.front();
        input.remove_prefix(1);
        switch (c) {
        case '{': return {Kind::open};
        case '}': return {Kind::close};
        case '=': return {Kind::equals};
        case ',': case ';': return {Kind::separator};
        case '"': case '\'': {
            std::string s;
            while (!input.empty()) {
                char ch=input.front(); input.remove_prefix(1);
                if (ch==c) return {Kind::string,std::move(s)};
                if (ch=='\\') {
                    if (input.empty()) break;
                    ch=input.front(); input.remove_prefix(1);
                }
                s.push_back(ch);
            }
            return {Kind::invalid};
        }
        default:
            auto end=input.find_first_of(" \t\r\n{},;=");
            std::string s(1,c);
            s.append(input.substr(0,end));
            input.remove_prefix(end==input.npos ? input.size() : end);
            return {Kind::word,std::move(s)};
        }
    }
    void advance() { token=next(); }
    bool table(int depth, bool active, int curve=-1) {
        if (depth>32 || token.kind!=Kind::open) return false;
        advance();
        bool pendingX=false;
        float x{};
        while (token.kind!=Kind::close) {
            if (token.kind==Kind::open) {
                if (!table(depth+1,false)) return false;
            } else {
                if (token.kind!=Kind::word && token.kind!=Kind::string) return false;
                auto key=std::move(token.text); advance();
                if (token.kind==Kind::equals) {
                    advance();
                    if (token.kind==Kind::open) {
                        bool isSettings=key=="settings" || key=="value";
                        settings|=isSettings;
                        if (!table(depth+1,isSettings,active ? curveIndex(key) : -1)) return false;
                    } else {
                        if (token.kind!=Kind::word && token.kind!=Kind::string) return false;
                        if (depth==1 && (key=="title" || (key=="internalName" && params.name.empty())))
                            params.name=token.text;
                        if (active) assign(params,key,token.text);
                        advance();
                    }
                } else if (curve>=0) {
                    float v;
                    if (!number(key,v)) return false;
                    if (pendingX) params.curves[curve].push_back({x,v});
                    else x=v;
                    pendingX=!pendingX;
                }
            }
            if (token.kind==Kind::separator) advance();
            else if (token.kind!=Kind::close) return false;
        }
        advance();
        return !pendingX;
    }
public:
    LightroomParams params;
    explicit Reader(std::string_view s):input(s) {}
    bool run() {
        if (input.starts_with("\xef\xbb\xbf")) input.remove_prefix(3);
        advance();
        if (token.kind==Kind::word && token.text=="s") {
            advance(); if (token.kind!=Kind::equals) return false; advance();
        }
        if (!table(1,false)) return false;
        if (token.kind==Kind::separator) advance();
        return settings && token.kind==Kind::end;
    }
};
}
bool parseLua(std::string_view s, LightroomParams& out) {
    Reader r(s);
    if (!r.run()) return false;
    out=std::move(r.params);
    return true;
}
}
