#pragma once
#include <charconv>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <optional>
#include <string_view>
#include <nlohmann/json.hpp>
namespace rexglue_guide::sync_owner {
inline uint64_t ParseXuid(const nlohmann::json& value) {
 if(!value.is_string())return 0;
 auto text=std::string_view(value.get_ref<const std::string&>());
 if(text.starts_with("0x")||text.starts_with("0X"))text.remove_prefix(2);
 if(text.empty()||text.size()>16)return 0;
 uint64_t out=0;
 const auto r=std::from_chars(text.data(),text.data()+text.size(),out,16);
 return r.ec==std::errc{}&&r.ptr==text.data()+text.size()?out:0;
}
enum class Kind {String,Integer,Boolean,Array,Object};
inline bool FieldTypes(const nlohmann::json& row,Kind kind,std::initializer_list<const char*> names){
 if(!row.is_object())return false;
 for(auto name:names){
  auto v=row.find(name);if(v==row.end())continue;
  bool ok=false;
  switch(kind){
   case Kind::String:ok=v->is_string();break;
   case Kind::Integer:ok=v->is_number_integer();break;
   case Kind::Boolean:ok=v->is_boolean();break;
   case Kind::Array:ok=v->is_array();break;
   case Kind::Object:ok=v->is_object();break;
  }
  if(!ok)return false;
 }
 return true;
}
inline bool UnsignedFields(const nlohmann::json& row,uint64_t max,std::initializer_list<const char*> names){
 for(auto name:names){
  auto v=row.find(name);if(v==row.end())continue;
  if(!v->is_number_integer())return false;
  if(v->is_number_unsigned()){if(v->get<uint64_t>()>max)return false;}
  else {const auto n=v->get<int64_t>();if(n<0||uint64_t(n)>max)return false;}
 }
 return true;
}
inline bool SignedFields(const nlohmann::json& row,int64_t min,int64_t max,std::initializer_list<const char*> names){
 for(auto name:names){
  auto v=row.find(name);if(v==row.end())continue;
  if(!v->is_number_integer())return false;
  if(v->is_number_unsigned()){if(v->get<uint64_t>()>uint64_t(max))return false;}
  else {const auto n=v->get<int64_t>();if(n<min||n>max)return false;}
 }
 return true;
}
inline bool ProfileShape(const nlohmann::json& row){
 return FieldTypes(row,Kind::String,{"gamertag","motto"}) &&
        UnsignedFields(row,std::numeric_limits<uint32_t>::max(),{"gamerscore"}) &&
        FieldTypes(row,Kind::Array,{"platforms"});
}
inline bool SameAccountEnvelope(const nlohmann::json& payload,uint64_t expected) {
 if(!expected||!payload.is_object())return false;
 auto me=payload.find("me");if(me==payload.end()||!me->is_object())return false;
 auto id=me->find("xuid");if(id==me->end()||ParseXuid(*id)!=expected||!ProfileShape(*me))return false;
 if(!FieldTypes(payload,Kind::String,{"public_ip","relay_key","themes_version","titles_version"}) ||
    !UnsignedFields(payload,65535,{"xts_port","relay_port"}) ||
    !SignedFields(payload,std::numeric_limits<int>::min(),std::numeric_limits<int>::max(),{"photo","theme_quota"}) ||
    !FieldTypes(payload,Kind::Boolean,{"admin"}))return false;
 for(auto name:{"friends","requests","notifications","messages"}) {
   auto x=payload.find(name);
   if(x!=payload.end()){
     if(!x->is_array())return false;
     for(const auto& row:*x){
       if(!row.is_object())return false;
       auto n=std::string_view(name);
       if(n=="friends"){
         if(!ProfileShape(row)||!FieldTypes(row,Kind::Boolean,{"online"})||
            !FieldTypes(row,Kind::String,{"presence","title_id"})||
            !SignedFields(row,std::numeric_limits<int64_t>::min(),std::numeric_limits<int64_t>::max(),{"last_seen"}))return false;
       }else if(n=="requests"){
         if(!ProfileShape(row)||!SignedFields(row,std::numeric_limits<int64_t>::min(),std::numeric_limits<int64_t>::max(),{"time"}))return false;
       }else if(n=="notifications"){
         if(!FieldTypes(row,Kind::String,{"kind","from","text"})||
            !UnsignedFields(row,std::numeric_limits<uint64_t>::max(),{"id"})||
            !SignedFields(row,std::numeric_limits<int>::min(),std::numeric_limits<int>::max(),{"from_gamerpic"})||
            !SignedFields(row,std::numeric_limits<int64_t>::min(),std::numeric_limits<int64_t>::max(),{"time"})||
            !FieldTypes(row,Kind::Boolean,{"unread"}))return false;
         auto data=row.find("data");if(data!=row.end()&&data->is_object()&&!FieldTypes(*data,Kind::String,{"session_id"}))return false;
       }else if(n=="messages"){
         if(!FieldTypes(row,Kind::String,{"with","text"})||
            !UnsignedFields(row,std::numeric_limits<uint64_t>::max(),{"id"})||
            !SignedFields(row,std::numeric_limits<int>::min(),std::numeric_limits<int>::max(),{"with_gamerpic"})||
            !SignedFields(row,std::numeric_limits<int64_t>::min(),std::numeric_limits<int64_t>::max(),{"time"})||
            !FieldTypes(row,Kind::Boolean,{"sent","unread"}))return false;
       }
     }
   }
 }
 return true;
}
}

