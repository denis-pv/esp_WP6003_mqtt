#include "zConsole.h"

// ---------- регистрация переменных ----------

void zConsole::addInt(const char* name, int* p, VarPerm perm,
                      int minV, int maxV, const char* comment) {
  VarEntry e;
  e.name = name; e.ptr = p; e.type = VT_INT; e.perm = perm;
  e.minVal = minV; e.maxVal = maxV;
  e.hasRange = (minV != 0 || maxV != 0);
  e.comment = comment;
  vars_.push_back(e);
}

void zConsole::addFloat(const char* name, float* p, VarPerm perm,
                        float minV, float maxV, const char* comment) {
  VarEntry e;
  e.name = name; e.ptr = p; e.type = VT_FLOAT; e.perm = perm;
  e.minVal = minV; e.maxVal = maxV;
  e.hasRange = (minV != 0.0f || maxV != 0.0f);
  e.comment = comment;
  vars_.push_back(e);
}

void zConsole::addString(const char* name, String* p, VarPerm perm,
                         const char* comment) {
  VarEntry e;
  e.name = name; e.ptr = p; e.type = VT_STRING; e.perm = perm;
  e.hasRange = false; e.comment = comment;
  vars_.push_back(e);
}

void zConsole::addBool(const char* name, bool* p, VarPerm perm,
                       const char* comment) {
  VarEntry e;
  e.name = name; e.ptr = p; e.type = VT_BOOL; e.perm = perm;
  e.hasRange = false; e.comment = comment;
  vars_.push_back(e);
}

void zConsole::addCommand(const char* name, const char* desc, CmdFn fn) {
  CmdEntry c; c.name = name; c.desc = desc; c.fn = fn;
  cmds_.push_back(c);
}

// ---------- поиск / форматирование / запись ----------

VarEntry* zConsole::find(const String& name) {
  for (auto& e : vars_) if (e.name == name) return &e;
  return nullptr;
}

String zConsole::formatValue(const VarEntry& e) {
  switch (e.type) {
    case VT_INT:    return String(*(int*)e.ptr);
    case VT_FLOAT:  return String(*(float*)e.ptr, 3);
    case VT_STRING: return "\"" + *(String*)e.ptr + "\"";
    case VT_BOOL:   return *(bool*)e.ptr ? "true" : "false";
  }
  return "";
}

bool zConsole::setValue(VarEntry& e, const String& raw) {
  if (e.perm == VP_RO) return false;
  switch (e.type) {
    case VT_INT: {
      long v = raw.toInt();
      if (e.hasRange && (v < e.minVal || v > e.maxVal)) return false;
      *(int*)e.ptr = (int)v;
      return true;
    }
    case VT_FLOAT: {
      float v = raw.toFloat();
      if (e.hasRange && (v < e.minVal || v > e.maxVal)) return false;
      *(float*)e.ptr = v;
      return true;
    }
    case VT_BOOL: {
      String s = raw; s.toLowerCase();
      bool v;
      if (s == "1" || s == "true" || s == "on") v = true;
      else if (s == "0" || s == "false" || s == "off") v = false;
      else return false;
      *(bool*)e.ptr = v;
      return true;
    }
    case VT_STRING: {
      String s = raw;
      if (s.length() >= 2 && s.startsWith("\"") && s.endsWith("\""))
        s = s.substring(1, s.length() - 1);
      *(String*)e.ptr = s;
      return true;
    }
  }
  return false;
}

// ---------- вывод ----------

static void pad(Stream& io, const String& s, size_t w) {
  io.print(s);
  for (size_t i = s.length(); i < w; i++) io.print(' ');
}

void zConsole::printHelp(Stream& io) {
  io.println("Commands:");
  pad(io, "  help", 18);  io.println("show this help");
  pad(io, "  vars", 18);  io.println("list all variables (name=value)");
  pad(io, "  export", 18); io.println("dump rw variables as name=value");
  pad(io, "  import", 18); io.println("load name=value lines, end with 'end'");
  pad(io, "  <var>", 18); io.println("read variable");
  pad(io, "  <var>=<value>", 18); io.println("set variable (rw only, quotes for spaces)");
  pad(io, "  <var>?", 18); io.println("show variable details");
  for (auto& c : cmds_) {
    pad(io, "  " + c.name, 18);
    io.println(c.desc);
  }
}

void zConsole::printVars(Stream& io) {
  for (auto& e : vars_)
    io.println(e.name + "=" + formatValue(e));
}

void zConsole::printVarInfo(VarEntry& e, Stream& io) {
  String out = e.name + ": type=";
  switch (e.type) {
    case VT_INT: out += "int"; break;
    case VT_FLOAT: out += "float"; break;
    case VT_STRING: out += "string"; break;
    case VT_BOOL: out += "bool"; break;
  }
  out += ", perm=" + String(e.perm == VP_RW ? "rw" : "ro");
  if (e.hasRange)
    out += ", range=[" + String(e.minVal) + ".." + String(e.maxVal) + "]";
  out += ", value=" + formatValue(e);
  if (e.comment.length()) out += ", comment=\"" + e.comment + "\"";
  io.println(out);
}

void zConsole::printExport(Stream& io) {
  for (auto& e : vars_)
    if (e.perm == VP_RW)
      io.println(e.name + "=" + formatValue(e));
}

// ---------- обработка строки ----------

String zConsole::process(const String& line, Stream& io) {
  String s = line; s.trim();
  if (s.length() == 0) return "";

  if (s == "help")   { printHelp(io);  return ""; }
  if (s == "vars")   { printVars(io);  return ""; }
  if (s == "export") { printExport(io); return ""; }

  // функции-команды (приоритет выше переменных)
  int sp = s.indexOf(' ');
  String cmdName = (sp < 0) ? s : s.substring(0, sp);
  String cmdArgs = (sp < 0) ? "" : s.substring(sp + 1);
  cmdArgs.trim();
  for (auto& c : cmds_) {
    if (c.name == cmdName) { c.fn(cmdArgs); return ""; }
  }

  // присваивание
  int eq = s.indexOf('=');
  if (eq > 0) {
    String name = s.substring(0, eq); name.trim();
    String val  = s.substring(eq + 1); val.trim();
    VarEntry* e = find(name);
    if (!e) return "ERROR: unknown variable '" + name + "'";
    if (e->perm == VP_RO) return "ERROR: '" + name + "' is read-only";
    if (!setValue(*e, val)) return "ERROR: invalid value for '" + name + "'";
    return name + " = " + formatValue(*e);
  }

  // информация
  if (s.endsWith("?")) {
    String name = s.substring(0, s.length() - 1); name.trim();
    VarEntry* e = find(name);
    if (!e) return "ERROR: unknown variable '" + name + "'";
    printVarInfo(*e, io);
    return "";
  }

  // чтение
  VarEntry* e = find(s);
  if (!e) return "ERROR: unknown '" + s + "' (try 'help')";
  return s + " = " + formatValue(*e);
}

// ---------- неблокирующий цикл ----------

void zConsole::tick(Stream& io) {
  while (io.available()) {
    char c = io.read();
    if (c == '\r') continue;
    if (c == '\n') {
      String line = importBuf_; importBuf_ = "";
      line.trim();
      if (line.length() == 0) continue;

      if (importing_) {
        if (line == "end") {
          importing_ = false;
          io.println("IMPORT done");
        } else {
          int eq = line.indexOf('=');
          if (eq <= 0) { io.println("skip: " + line); continue; }
          String n = line.substring(0, eq); n.trim();
          String v = line.substring(eq + 1); v.trim();
          VarEntry* e = find(n);
          if (!e || e->perm == VP_RO || !setValue(*e, v))
            io.println("ERR: " + line);
          else
            io.println("OK: " + n + "=" + formatValue(*e));
        }
      } else {
        if (line == "import") {
          importing_ = true;
          io.println("IMPORT: send name=value lines, end with 'end'");
        } else {
          String r = process(line, io);
          if (r.length()) io.println(r);
        }
      }
    } else {
      if (importBuf_.length() < 256) importBuf_ += c;
    }
  }
}