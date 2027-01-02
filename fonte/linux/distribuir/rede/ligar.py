"""ligar.py <OptiScaler.ini> <set>: chooses a weights set for Preset B, unless the player has already chosen one. Every other line stays as it is."""
import os, re, sys
path, name = sys.argv[1:]; line = 'WeightsSetB = ' + name
text = open(path, encoding='utf-8', errors='surrogateescape', newline='').read() if os.path.exists(path) else ''
end = '\r\n' if '\r\n' in text else '\n'
table = re.search(r'(?ims)^\[DlssNr\][^\n]*(?:\n|\Z)(.*?)(?=^\[|\Z)', text)
if not table: new = text + (end if text and not text.endswith('\n') else '') + '[DlssNr]' + end + line + end
else:
    body = table[1]; key = re.search(r'(?im)^WeightsSetB[ \t]*=[ \t]*([^\r\n]*)', body)
    old = re.search(r'(?im)^WeightsSet[ \t]*=[ \t]*([^\r\n]*)', body)
    if any(k and k[1].strip().lower() not in ('', 'auto') for k in (key, old)): print('kept'); sys.exit(0)
    body = body[:key.start()] + line + body[key.end():] if key else line + end + body
    new = text[:table.start(1)] + ('' if text[:table.start(1)].endswith('\n') else end) + body + text[table.end(1):]
os.makedirs(os.path.dirname(path), exist_ok=True)
with open(path + '.novo', 'w', encoding='utf-8', errors='surrogateescape', newline='') as f: f.write(new)
if os.path.exists(path): os.chmod(path + '.novo', os.stat(path).st_mode & 0o777)
os.replace(path + '.novo', path); print('on')
