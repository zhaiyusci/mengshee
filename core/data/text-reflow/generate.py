# SPDX-License-Identifier: GPL-2.0-or-later
# Regenerate from the four upstream input files recorded in SOURCE.json.
from pathlib import Path
import re,hashlib,json,sys
src=Path(sys.argv[1]); dest=Path(__file__).resolve().parent
words=set()
for name in ['en_US.txt','en_GB-ise.txt']:
 words.update(x for x in (src/name).read_text(encoding='utf-8').splitlines() if re.fullmatch('[a-z]+',x))
compounds=set()
for line in (src/'scowl.txt').read_text(encoding='utf-8').splitlines():
 if re.match(r'\d',line):
  line=re.sub(r'<[^>]*>','',line.split('#')[0])
  compounds.update(re.findall(r"(?<![A-Za-z'-])([a-z]+(?:-[a-z]+)+)(?![A-Za-z'-])",line))
(dest/'english-words.txt').write_text('\n'.join(sorted(words|compounds))+'\n',encoding='utf-8')
(dest/'SCOWL-Copyright.txt').write_bytes((src/'SCOWL-Copyright').read_bytes())
meta={'source':'https://github.com/en-wl/wordlist-diff/tree/rel-2026.02.25','release':'rel-2026.02.25','sources':{name:hashlib.sha256((src/name).read_bytes()).hexdigest() for name in ['en_US.txt','en_GB-ise.txt','scowl.txt','SCOWL-Copyright']},'generation':'Union of lowercase ASCII whole words from en_US.txt and en_GB-ise.txt; plus lowercase ASCII hyphenated spellings from numbered scowl.txt data rows, excluding annotations in angle brackets and comments. Compound spellings are vetoes, including rare variants. No POS metadata is retained.','words':len(words),'compounds':len(compounds)}
(dest/'SOURCE.json').write_text(json.dumps(meta,indent=2)+'\n',encoding='utf-8')
print(meta['words'],meta['compounds'])
for w in ['international','inter-national','well-known','resign','re-sign','re-cover','re-form']: print(w,w in words|compounds)
