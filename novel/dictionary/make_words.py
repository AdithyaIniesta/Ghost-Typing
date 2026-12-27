"""Makes novel/dictionary/words.txt from WordNet 3.1 and Webster's 1913 dictionary.

Each line is a word, a tab, and JSON: "b" are the words an irregular form comes
from, "m" are the meanings by kind of word, "old" marks Webster entries, and
"name" words that are only written with a capital.
"""
import collections, glob, json, os, re, sys
wordnet, exceptions, webster, out = sys.argv[1:5]
KINDS = [("noun", "noun"), ("verb", "verb"), ("adj", "adjective"), ("adv", "adverb")]
word_ok = re.compile(r"[a-z][a-z'\-]*$")
entries = collections.defaultdict(dict)
common = set()
for file, kind in KINDS:
    data = open(f"{wordnet}/data.{file}", "rb").read()
    for line in open(f"{wordnet}/index.{file}", encoding="latin1"):
        if line.startswith(" "): continue
        f = line.split(); word = f[0]
        if not word_ok.match(word): continue
        count = int(f[2]); used = int(f[5 + int(f[3])]); offsets = f[-count:]
        meanings = []
        for offset in offsets[:4]:
            record = data[int(offset):data.index(b"\n", int(offset))].decode("latin1")
            gloss = record.split("|", 1)[1].strip()
            if re.search(r" " + re.escape(word) + r"(\([a-z]+\))? ", record.split("|")[0]): common.add(word)
            examples = re.findall(r'"([^"]+)"', gloss)
            text = re.sub(r'[;:]?\s*"[^"]*"(\s*-\s*[^;"]+)?', "", gloss).strip(" ;")
            if not text: continue
            fitting = [e for e in examples if len(e) <= 110]
            stem = word[:max(3, len(word) - 2)]
            example = next((e for e in fitting if stem in e.lower()), "")
            meanings.append([text, example] if example else [text])
        if meanings: entries[word].setdefault("m", []).append((used, kind, meanings))
for word, entry in entries.items():
    if word not in common: entry["name"] = 1
    entry["m"] = [[kind, meanings] for used, kind, meanings in sorted(entry["m"], key=lambda x: -x[0])]
irregular = collections.defaultdict(list)
for path in glob.glob(exceptions + "/**/*.exc", recursive=True):
    for line in open(path, encoding="latin1"):
        f = line.split()
        for base in f[1:]:
            if word_ok.match(f[0]) and base in entries and base != f[0] and base not in irregular[f[0]]: irregular[f[0]].append(base)
for word, bases in irregular.items():
    if bases:
        entries[word]["b"] = bases[:2]
old = {w.lower(): t for w, t in json.load(open(webster)).items()}
def tidy(text):
    text = re.sub(r"\s+", " ", text).strip()
    first = re.match(r"1\. (.*?)(?= 2\. |$)", text)
    senses = re.split(r" (?=\d\. )", text) if first else [text]
    result = []
    for sense in senses[:3]:
        sense = re.sub(r"^\d\. ", "", sense)
        if len(sense) > 260: sense = (re.match(r".{60,260}?[.;](?= )", sense) or re.match(r".{1,250}(?= )", sense)).group(0).rstrip(";") 
        if sense: result.append([sense])
    return result
for word, text in old.items():
    if word in entries and ("m" in entries[word] or "b" in entries[word]) or not word_ok.match(word) or not text.strip(): continue
    same = re.match(r"(?:Same as|See|See under) ([A-Z][a-z\-]+)[.,]?(?: \[.*\])?$", text.strip())
    if same and same.group(1).lower() in entries: entries[word]["b"] = [same.group(1).lower()]; continue
    if same and same.group(1).lower() in old: text = old[same.group(1).lower()]
    meanings = tidy(text)
    if meanings: entries[word]["m"] = [["", meanings]]; entries[word]["old"] = 1
PLAIN = """the|points to one particular person or thing, or one already mentioned|She closed the door
a|one, but not a particular one|A man was waiting outside
an|the form of "a" before a vowel sound|An old house stood there
of|belonging to, made from, or about|The roof of the house
to|towards; also marks the basic form of a verb|She walked to the river
and|joins words or sentences|Bread and butter
or|joins choices|Tea or coffee
but|introduces something different or surprising|He ran, but he was late
nor|and not|He neither wrote nor called
for|meant to help or reach; because of; during|A letter for you
from|shows where something starts|A train from Mysore
with|together; by means of; having|A man with a stick
without|not having|He left without a word
into|to the inside of|She went into the room
upon|on; soon after|The book lay upon the table
unto|to (old use)|Do unto others
if|on the condition that|If it rains, we stay
because|for the reason that|He stayed because he was tired
although|in spite of the fact that|Although it was late, she waited
though|in spite of the fact that; however|Though old, he was strong
unless|except if|Unless you hurry, we shall be late
until|up to the time that|Wait until dark
than|used when comparing|Taller than his brother
that|points to a person or thing further away, or introduces a statement|He said that he would come
this|points to the person or thing that is near|This is my house
these|the plural of "this"|These books are mine
those|the plural of "that"|Those were good days
who|what or which person|Who is there?
whom|which person, when something is done to that person|The man whom I met
whose|belonging to which person|Whose hat is this?
which|what one or ones|Which road shall we take?
what|asks for information about something|What is that noise?
he|the man or boy already mentioned|He smiled
she|the woman or girl already mentioned|She smiled
it|the thing or animal already mentioned|It was cold
they|the people or things already mentioned|They left early
them|the people or things already mentioned, when something is done to them|I saw them
we|the speaker and others|We live here
you|the person or people spoken to|You are right
him|the man or boy already mentioned, when something is done to him|I saw him
her|the woman or girl already mentioned, or belonging to her|Her voice was low
his|belonging to him|His coat was wet
their|belonging to them|Their house is old
our|belonging to us|Our train is late
your|belonging to you|Your tea is cold
my|belonging to me|My name is Karim
shall|will, or ought to|I shall return
should|ought to; used for advice|You should rest
would|the past or polite form of "will"|He said he would come
could|was able to; might|She could hear them
might|may possibly|It might rain
must|have to; is certainly|You must go now
ought|should, because it is right|You ought to thank him
cannot|is not able to|I cannot see
thou|you (one person, old use)|Thou art kind
thee|you, when something is done to you (old use)|I thank thee
thy|your (old use)|Thy will be done
thine|yours (old use)|The land is thine
ye|you (several people, old use)|Come, all ye faithful
hath|has (old use)|He hath spoken
doth|does (old use)|So he doth say
whilst|while|Whilst he slept, they left
amongst|among; in the middle of|He stood amongst friends"""
for row in PLAIN.split("\n"):
    word, text, example = row.split("|")
    entries[word] = {"m": [["", [[text, example]]]]}
lines = [w + "\t" + json.dumps(e, ensure_ascii=False, separators=(",", ":")) for w, e in entries.items() if e.get("m") or e.get("b")]
lines.sort(key=lambda line: line.split("\t")[0].encode())
os.makedirs(os.path.dirname(out), exist_ok=True)
open(out, "w", encoding="utf8", newline="\n").write("\n".join(lines) + "\n")
print(len(lines), "words", os.path.getsize(out) / 1e6, "MB")
