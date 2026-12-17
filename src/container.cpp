#include "book.hpp"

namespace lint {
namespace {
struct Control final : Visitor {
    Container& ocf;
    Set ids;
    bool obfuscated=false;
    u32 groups=0;
    View root;
    Control(Context c,Container& data,View name) : Visitor(c,"application/xml",true),ocf(data),root(name) {}
    void open(QName name,Attrs a) override {
        if (depth==1) {
            if (!name.is(ns_container,root)) syntax("Expected the OCF "+quote(root)+" root element.");
            if (root=="container" && a.get("version")!="1.0") syntax("Expected container version 1.0.");
            return;
        }
        if (root=="container") {
            if (depth==2) {
                if (name.is(ns_container,"rootfiles")) {
                    if (++groups!=1) syntax("Only one rootfiles element is permitted.");
                } else if (!name.is(ns_container,"links")) syntax("Unexpected child of container.");
            }
            if (depth==3 && name.is(ns_container,"rootfile")) {
                if (a.get("media-type")!=opf) return;
                auto value=a.get("full-path");
                if (!value.data()) {err("OPF-016","Rootfile is missing full-path.",pos());return;}
                if (trim(value).empty()) {err("OPF-017","The package path cannot be empty.",pos());return;}
                if (ocf.roots.size()>=16 || value.size()>max_token) limit("Too many or oversized rootfiles.");
                if (value.starts_with('/') || value.find("../")!=View::npos || value.find('\\')!=View::npos)
                    err("RSC-026","Invalid package path.",pos());
                else if (std::find(ocf.roots.begin(),ocf.roots.end(),value)!=ocf.roots.end())
                    syntax("Duplicate package reference.");
                else ocf.roots.emplace_back(value);
            }
            return;
        }
        if (auto id=a.get("Id");!id.empty() && !ids.emplace(id).second) syntax("Duplicate XML Id.");
        if (root=="encryption") {
            if (depth==2 && (name.uri!=ns_enc || !one_of(name.local,"EncryptedData","EncryptedKey")))
                syntax("Unexpected encryption child.");
            if (name.is(ns_enc,"EncryptedData")) obfuscated=false;
            if (name.is(ns_enc,"EncryptionMethod"))
                obfuscated=one_of(required(a,"Algorithm"),"http://www.idpf.org/2008/embedding",
                                  "http://ns.adobe.com/pdf/enc#RC");
            if (name.is(ns_enc,"CipherReference")) {
                auto target=resolve(*this,pos(),{},required(a,"URI"));
                if (target.local()) (obfuscated ? ocf.obfuscated : ocf.encrypted).insert(target.path);
            }
            if (name.local=="Compression") {
                if (!one_of(a.get("Method"),"0","8")) syntax("Unsupported compression method.");
                auto n=required(a,"OriginalLength");
                if (!std::all_of(n.begin(),n.end(),digit)) syntax("Expected a numeric OriginalLength.");
            }
        } else if (root=="signatures" && depth==2 && !name.is("http://www.w3.org/2000/09/xmldsig#","Signature"))
            syntax("Expected an XML signature.");
    }
    void finish() override {
        if (root=="container" && ocf.roots.empty()) err("RSC-003","No EPUB package is declared in container.xml.");
    }
};
} // namespace
Container read_container(Archive& archive,Xml& xml,Log& log) {
    Container ocf;
    auto read=[&](View path,View name) {
        if (auto entry=archive.find(path)) {
            if (entry->size>4*MiB) limit("OCF control file exceeds 4 MiB.");
            Control control({log,path},ocf,name);
            xml.parse(archive,*entry,control);
        } else if (name=="container") Context{log,path}.fatal("RSC-002","Missing META-INF/container.xml.");
    };
    read(container_path,"container");
    read("META-INF/encryption.xml","encryption");
    read("META-INF/signatures.xml","signatures");
    return ocf;
}
} // namespace lint
