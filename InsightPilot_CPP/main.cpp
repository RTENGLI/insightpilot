#include <crow.h>
#include <cpr/cpr.h>
#include <nlohmann/json.hpp>
#include <sqlite3.h>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>
using json = nlohmann::json;

void load_env(const std::string& path){
  std::ifstream f(path); if(!f) return;
  std::string line; while(std::getline(f,line)){ if(line.empty()||line[0]=='#') continue;
    auto p=line.find('='); if(p==std::string::npos) continue;
    std::string k=line.substr(0,p), v=line.substr(p+1);
#ifdef _WIN32
    _putenv_s(k.c_str(), v.c_str());
#else
    setenv(k.c_str(), v.c_str(), 1);
#endif
  }
}
uint64_t fnv1a64(const std::string& s){ uint64_t h=1469598103934665603ull; for(unsigned char c:s){h^=c; h*=1099511628211ull;} return h; }
struct Table{ std::vector<std::string> headers; std::vector<std::vector<std::string>> rows; };
Table parse_csv(const std::string& csv){
  Table t; std::istringstream in(csv); std::string line; bool head=false;
  while(std::getline(in,line)){ std::stringstream ss(line); std::string cell; std::vector<std::string> cols;
    while(std::getline(ss,cell,',')) cols.push_back(cell);
    if(!head){ t.headers=cols; head=true; } else { if(!cols.empty()){ cols.resize(t.headers.size()); t.rows.push_back(cols);} }
  } return t;
}
bool isnum(const std::string& s){ if(s.empty()) return false; char* e=nullptr; strtod(s.c_str(), &e); return e && *e=='\0'; }
json build_chart(const Table& t){
  if(t.headers.size()<2||t.rows.empty()) return json();
  int cat=-1,num=-1, cols=(int)t.headers.size();
  for(int j=0;j<cols;++j){ int numeric=0,sample=0; for(size_t i=0;i<t.rows.size()&&sample<20;++i,++sample) if(isnum(t.rows[i][j])) numeric++;
    if(numeric==sample){ if(num==-1) num=j; } else { if(cat==-1) cat=j; } }
  if(cat==-1||num==-1) return json();
  std::unordered_map<std::string,double> agg;
  for(auto& r: t.rows){ double v= isnum(r[num])? std::stod(r[num]):0.0; agg[r[cat]]+=v; }
  std::vector<std::string> x; std::vector<double> y; for(auto& kv: agg){ x.push_back(kv.first); y.push_back(kv.second); }
  json trace={{"type","bar"},{"x",x},{"y",y},{"name",t.headers[num]}};
  json layout={{"title","Aggregated "+t.headers[num]+" by "+t.headers[cat]},{"xaxis",{{"title",t.headers[cat]}}},{"yaxis",{{"title",t.headers[num]}}}};
  return json{{"data", json::array({trace})}, {"layout", layout}};
}

// SQLite cache
sqlite3* gdb=nullptr;
void ensure_schema(){
  const char* sql = "CREATE TABLE IF NOT EXISTS insights(id INTEGER PRIMARY KEY AUTOINCREMENT, dataset_hash TEXT, question TEXT, summary TEXT, chart_json TEXT, created_at DATETIME DEFAULT CURRENT_TIMESTAMP);"
                    "CREATE UNIQUE INDEX IF NOT EXISTS uq ON insights(dataset_hash,question);";
  char* err=nullptr; if(sqlite3_exec(gdb, sql, nullptr, nullptr, &err)!=SQLITE_OK){ fprintf(stderr,"SQLite: %s\n", err); sqlite3_free(err); }
}
bool cache_get(const std::string& h, const std::string& q, std::string& s, std::string& c){
  sqlite3_stmt* st; if(sqlite3_prepare_v2(gdb,"SELECT summary, chart_json FROM insights WHERE dataset_hash=? AND question=?",-1,&st,nullptr)!=SQLITE_OK) return false;
  sqlite3_bind_text(st,1,h.c_str(),-1,SQLITE_TRANSIENT); sqlite3_bind_text(st,2,q.c_str(),-1,SQLITE_TRANSIENT);
  bool ok=false; if(sqlite3_step(st)==SQLITE_ROW){ s=(const char*)sqlite3_column_text(st,0); c=(const char*)sqlite3_column_text(st,1); ok=true; } sqlite3_finalize(st); return ok;
}
void cache_put(const std::string& h, const std::string& q, const std::string& s, const std::string& c){
  sqlite3_stmt* st; if(sqlite3_prepare_v2(gdb,"INSERT OR REPLACE INTO insights(dataset_hash,question,summary,chart_json) VALUES(?,?,?,?)",-1,&st,nullptr)!=SQLITE_OK) return;
  sqlite3_bind_text(st,1,h.c_str(),-1,SQLITE_TRANSIENT); sqlite3_bind_text(st,2,q.c_str(),-1,SQLITE_TRANSIENT);
  sqlite3_bind_text(st,3,s.c_str(),-1,SQLITE_TRANSIENT); sqlite3_bind_text(st,4,c.c_str(),-1,SQLITE_TRANSIENT); sqlite3_step(st); sqlite3_finalize(st);
}

std::string openai_summary(const std::string& model, const std::string& prompt){
  json payload={{"model",model},{"messages", json::array({ {{"role","system"},{"content","You are a concise business data analyst."}}, {{"role","user"},{"content",prompt}} })}};
  auto r=cpr::Post(cpr::Url{"https://api.openai.com/v1/chat/completions"},
                   cpr::Header{{"Authorization", std::string("Bearer ")+(getenv("OPENAI_API_KEY")?getenv("OPENAI_API_KEY"):"")},{"Content-Type","application/json"}},
                   cpr::Body{payload.dump()});
  if(r.status_code>=200 && r.status_code<300){ auto j=json::parse(r.text); try{ return j["choices"][0]["message"]["content"].get<std::string>(); }catch(...){ return "No summary."; } }
  return "OpenAI error: "+std::to_string(r.status_code);
}

int main(){
  load_env(".env");
  std::string dbpath = getenv("DB_PATH")?getenv("DB_PATH"):"insightpilot.db";
  if(sqlite3_open(dbpath.c_str(), &gdb)!=SQLITE_OK){ fprintf(stderr,"SQLite open failed\n"); return 1; }
  ensure_schema();

  crow::SimpleApp app;

  CROW_ROUTE(app, "/")([](){
    std::ifstream f("static/index.html"); std::stringstream b; b<<f.rdbuf(); return crow::response(b.str());
  });
  CROW_ROUTE(app, "/static/<string>")([](const std::string& name){
    std::ifstream f("static/"+name, std::ios::binary); if(!f) return crow::response(404);
    std::stringstream b; b<<f.rdbuf(); auto resp=crow::response(b.str());
    if(name.find(".js")!=std::string::npos) resp.add_header("Content-Type","text/javascript");
    else if(name.find(".css")!=std::string::npos) resp.add_header("Content-Type","text/css");
    return resp;
  });

  CROW_ROUTE(app, "/analyze").methods(crow::HTTPMethod::Post)([](const crow::request& req){
    try{
      auto j = json::parse(req.body);
      std::string q = j.value("question","");
      std::string csv = j.value("csvData","");
      if(csv.empty()) return crow::response(400, "csvData required");

      auto t = parse_csv(csv);
      auto chart = build_chart(t);
      std::string model = getenv("OPENAI_MODEL")?getenv("OPENAI_MODEL"):"gpt-4o-mini";

      std::ostringstream p; p<<"Columns: "; for(size_t i=0;i<t.headers.size();++i){ if(i) p<<", "; p<<t.headers[i]; }
      p<<"\nSample first 5 rows:\n"; for(size_t i=0;i<t.rows.size() && i<5; ++i){ for(size_t j2=0;j2<t.rows[i].size();++j2){ if(j2) p<<", "; p<<t.rows[i][j2]; } p<<"\n"; }
      p<<"Question: "<<q;

      std::string hash = std::to_string(fnv1a64(csv));
      std::string s_cached, c_cached;
      if(cache_get(hash, q, s_cached, c_cached)){
        json resp={{"summary", s_cached},{"chart", json::parse(c_cached)}}; return crow::response(resp.dump());
      }

      std::string summary = openai_summary(model, p.str());
      json resp={{"summary", summary},{"chart", chart}};
      cache_put(hash, q, summary, resp["chart"].dump());
      return crow::response(resp.dump());
    } catch(const std::exception& e){
      return crow::response(500, e.what());
    }
  });

  int port = 5000; if(getenv("PORT")) port = std::stoi(getenv("PORT"));
  app.port(port).multithreaded().run();
  sqlite3_close(gdb);
  return 0;
}
