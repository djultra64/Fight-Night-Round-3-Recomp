// Replacement of the retired 900p and 1800p presets. Work: djultra64.
#include "port_settings_migration.h"
#include <cstdlib>
#include <iostream>
using namespace fnr3::port;
namespace fs=std::filesystem;
void check(bool c,const char* m){if(!c){std::cerr<<m<<'\n';std::exit(1);}}
std::string read(const fs::path& p){std::ifstream f(p,std::ios::binary);return {(std::istreambuf_iterator<char>(f)),{}};}
void write(const fs::path& p,const std::string& s){std::ofstream f(p,std::ios::binary);f<<s;}
int main(){
 const auto root=fs::temp_directory_path()/("fnr3-migration-contract-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 fs::create_directories(root);
 const auto file=root/"port-settings.toml",backup=root/"port-settings.before-native-canvas.toml";
 check(!MigrateRetiredResolution(file)&&fs::is_empty(root),"A missing file is not created");
 // Files written by 1.0.9: every other setting is kept.
 for(auto [from,to]:{std::pair{"900p","1080p"},std::pair{"1800p","2160p"}}){
  PortSettings s;s.graphics={"720p","fxaa","16x",true,30};s.input_family="switch";
  std::string old=SerializePortSettings(s),expected=old;
  old.replace(old.find("720p"),4,from);expected.replace(expected.find("720p"),4,to);
  write(file,old);
  const auto change=MigrateRetiredResolution(file);
  check(change&&change->from==from&&change->to==to&&change->backup==backup,"Retired preset reported");
  check(read(file)==expected,"Only the resolution changes");
  check(read(backup)==old,"Previous settings kept byte for byte");
  check(!MigrateRetiredResolution(file)&&read(backup)==old,"Second start changes nothing");
 }
 // Edited by hand: comments, spacing, quotes, CRLF and a missing final newline.
 const std::string edited="# fnr3_resolution = \"900p\"\r\nfnr3_fxaa = \"none\"\r\n  fnr3_resolution\t= '900p' # 900p\r\nvsync = true";
 std::string fixed=edited;fixed.replace(fixed.find("'900p'")+1,4,"1080p");
 write(file,edited);check(MigrateRetiredResolution(file)&&read(file)==fixed,"Comments and line endings survive");
 // Native, unknown, absent and out-of-scope values are left alone.
 fs::remove(backup);
 for(const std::string text:{std::string("fnr3_resolution = \"720p\"\n"),std::string("fnr3_resolution = \"1080p\"\n"),
     std::string("fnr3_resolution = \"1440p\"\n"),std::string("fnr3_resolution = \"2160p\"\n"),
     std::string("fnr3_resolution = \"9000p\"\n"),std::string("fnr3_fxaa = \"none\"\n"),std::string(""),
     std::string("[other]\nfnr3_resolution = \"900p\"\n"),std::string("fnr3_resolution_note = \"900p\"\n")}){
  write(file,text);check(!MigrateRetiredResolution(file)&&read(file)==text,"Other values untouched");
 }
 check(!fs::exists(backup),"No backup without a change");
 // The settings survive when the backup cannot be written.
 fs::create_directories(backup/"occupied");write(file,"fnr3_resolution = \"900p\"\n");
 bool failed=false;try{(void)MigrateRetiredResolution(file);}catch(const std::exception&){failed=true;}
 check(failed&&read(file)=="fnr3_resolution = \"900p\"\n","No change without a backup");
 fs::remove_all(backup);
 unsigned files=0;for(const auto& entry:fs::directory_iterator(root)){(void)entry;++files;}check(files==1,"No temporary files left behind");
 fs::remove_all(root);std::cout<<"PASS retired presets migrate once, keep a backup and touch nothing else\n";
}
