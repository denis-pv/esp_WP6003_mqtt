#pragma once
#include <Arduino.h>
#include <vector>

enum VarType { VT_INT, VT_FLOAT, VT_STRING, VT_BOOL };
enum VarPerm { VP_RW, VP_RO };

typedef void (*CmdFn)(const String& args);

struct VarEntry {
  String   name;
  void*    ptr;
  VarType  type;
  VarPerm  perm;
  double   minVal;
  double   maxVal;
  String   comment;
  bool     hasRange;
};

struct CmdEntry {
  String  name;
  String  desc;
  CmdFn   fn;
};

class zConsole {
public:
  // --- регистрация переменных ---
  void addInt(const char* name, int* p, VarPerm perm,
              int minV = 0, int maxV = 0, const char* comment = "");
  void addFloat(const char* name, float* p, VarPerm perm,
                float minV = 0, float maxV = 0, const char* comment = "");
  void addString(const char* name, String* p, VarPerm perm,
                 const char* comment = "");
  void addBool(const char* name, bool* p, VarPerm perm,
               const char* comment = "");

  // --- регистрация функций-команд ---
  void addCommand(const char* name, const char* desc, CmdFn fn);

  // --- основной цикл ---
  void tick(Stream& io);

private:
  std::vector<VarEntry> vars_;
  std::vector<CmdEntry> cmds_;

  bool   importing_ = false;
  String importBuf_;

  VarEntry* find(const String& name);
  String    formatValue(const VarEntry& e);
  bool      setValue(VarEntry& e, const String& raw);
  String    process(const String& line, Stream& io);

  void printHelp(Stream& io);
  void printVars(Stream& io);
  void printVarInfo(VarEntry& e, Stream& io);
  void printExport(Stream& io);
};