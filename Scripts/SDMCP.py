"""Run with the engine's bundled Python. Only connect to the local Enchanter editor."""
import json, sys, pathlib, urllib.request, os
url = "http://127.0.0.1:"+os.getenv("SD_MCP_PORT","8049")+"/mcp"
headers = {"Content-Type":"application/json","Accept":"application/json, text/event-stream"}
def call(method,params=None,n=1):
    body=dict(jsonrpc="2.0",method=method,params=params or {})
    if n: body["id"]=n
    with urllib.request.urlopen(urllib.request.Request(url,json.dumps(body).encode(),headers),timeout=240) as response:
        token=response.headers.get("Mcp-Session-Id")
        if token: headers["Mcp-Session-Id"]=token
        raw=response.read().decode()
        if not raw: return
        if raw.startswith(("event:","data:")): raw=next(s[5:] for s in raw.splitlines() if s.startswith("data:"))
        result=json.loads(raw)
        if "error" in result: raise RuntimeError(result["error"])
        return result["result"]
call("initialize",dict(protocolVersion="2025-06-18",capabilities={},clientInfo=dict(name="Enchanter",version="1")))
call("notifications/initialized",n=None)
if len(sys.argv)==1: print(call("tools/call",dict(name="list_toolsets")))
else:
    code=sys.argv[1]
    if code.endswith(".py"): code=pathlib.Path(code).read_text(encoding="utf-8-sig")
    r=call("tools/call",dict(name="call_tool",arguments=dict(toolset_name="editor_toolset.toolsets.python_scripting.PythonScriptingTools",tool_name="execute_python" if code!="read_me" else code,arguments=dict(script=dict(content=code)) if code!="read_me" else {})),2)
    for entry in r["content"]: print(entry.get("text",""))
    if r.get("isError"): sys.exit(1)