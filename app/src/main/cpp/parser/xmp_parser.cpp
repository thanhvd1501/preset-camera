#include "lightroom_params.h"
#include <pugixml.hpp>

namespace presetcam {
namespace {
bool qualified(pugi::xml_node context, std::string_view name, std::string_view uri,
               std::string_view& local) {
    auto colon=name.find(':');
    if (colon==name.npos) return false;
    local=name.substr(colon+1);
    auto declaration="xmlns:"+std::string(name.substr(0,colon));
    for (;context;context=context.parent()) {
        if (auto ns=context.attribute(declaration.c_str())) return ns.value()==uri;
    }
    return false;
}
struct Reader : pugi::xml_tree_walker {
    LightroomParams params;
    bool found{};
    bool for_each(pugi::xml_node& node) override {
        constexpr auto rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#";
        constexpr auto crs="http://ns.adobe.com/camera-raw-settings/1.0/";
        std::string_view key;
        std::string_view tag=node.name();
        if (!tag.ends_with(":Description") || !qualified(node,tag,rdf,key)) return true;
        // Local corrections can contain nested RDF descriptions with their own sliders.
        for (auto parent=node.parent();parent;parent=parent.parent()) {
            std::string_view ancestor=parent.name();
            if (ancestor.ends_with(":Description") && qualified(parent,ancestor,rdf,key)) return true;
        }
        for (auto a:node.attributes()) if (qualified(node,a.name(),crs,key)) {
            found=true;
            if (key=="Name") params.name=a.value();
            else assign(params,key,a.value());
        }
        for (auto c:node.children()) if (qualified(c,c.name(),crs,key)) {
            found=true;
            int index=curveIndex(key);
            if (key=="Name") {
                params.name=c.child_value();
                for (auto li:c.first_child().children()) {
                    if (params.name.empty() || std::string_view(li.attribute("xml:lang").value())=="x-default")
                        params.name=li.child_value();
                }
            } else if (index>=0) {
                auto& points=params.curves[index];
                for (auto li:c.first_child().children()) {
                    std::string_view pair=li.child_value();
                    auto comma=pair.find(',');
                    Point v{};
                    if (comma!=pair.npos && number(pair.substr(0,comma),v[0]) &&
                        number(pair.substr(comma+1),v[1])) points.push_back(v);
                }
            } else assign(params,key,c.child_value());
        }
        return true;
    }
};
}
bool parseXmp(std::string_view bytes, LightroomParams& out) {
    pugi::xml_document doc;
    if (!doc.load_buffer(bytes.data(),bytes.size())) return false;
    Reader reader;
    doc.traverse(reader);
    if (reader.found) out=std::move(reader.params);
    return reader.found;
}
}
