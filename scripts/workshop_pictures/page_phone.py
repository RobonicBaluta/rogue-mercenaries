"""A page as a phone shows it: headless Edge at 390 px wide (CDP device emulation; a headless window can't be narrower than
about 500 px), the whole page saved as a PNG, and every element that pokes out past the right edge listed.

    python scripts/workshop_pictures/page_phone.py URL OUT.png [WIDTH]

URL can be a file:/// path to a workshop page's index.html. Needs the websocket-client package (not -I: it is installed
for the user). Elements inside .deck (a sideways carousel) are allowed past the edge.
"""
import base64, json, subprocess, sys, tempfile, time, urllib.request
import websocket
url, out, W = sys.argv[1], sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 390
edge = r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe"
tmp = tempfile.mkdtemp()
p = subprocess.Popen([edge, "--headless=new", "--disable-gpu", "--remote-debugging-port=9333", "--user-data-dir=" + tmp, "about:blank"])
for _ in range(50):
    try:
        tabs = json.load(urllib.request.urlopen("http://127.0.0.1:9333/json")); break
    except Exception: time.sleep(0.2)
ws = websocket.create_connection([t for t in tabs if t["type"] == "page"][0]["webSocketDebuggerUrl"], suppress_origin=True)
n = [0]
def cdp(m, **k):
    n[0] += 1; ws.send(json.dumps({"id": n[0], "method": m, "params": k}))
    while True:
        r = json.loads(ws.recv())
        if r.get("id") == n[0]: return r.get("result", {})
cdp("Emulation.setDeviceMetricsOverride", width=W, height=844, deviceScaleFactor=1, mobile=True)
cdp("Page.enable"); cdp("Page.navigate", url=url); time.sleep(3)
js = """(() => { const w = innerWidth, o = [];
 for (const n of document.querySelectorAll('body *')) { const r = n.getBoundingClientRect();
   if (r.width && r.right > w + 1 && !n.closest('.deck') && !n.closest('[hidden]')) o.push(n.tagName + '.' + n.className + ' ' + Math.round(r.right)); }
 return JSON.stringify({w, sw: document.documentElement.scrollWidth, h: document.documentElement.scrollHeight, over: o.slice(0, 15)}); })()"""
r = cdp("Runtime.evaluate", expression=js, returnByValue=True)["result"]["value"]; print(r)
h = json.loads(r)["h"]
shot = cdp("Page.captureScreenshot", format="png", captureBeyondViewport=True, clip={"x": 0, "y": 0, "width": W, "height": h, "scale": 1})
open(out, "wb").write(base64.b64decode(shot["data"]))
ws.close(); p.terminate()
