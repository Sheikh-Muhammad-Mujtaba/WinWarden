.pragma library
// Fuzzy matching for the command palette. A higher score is a better match; -1 means no match.
// Order of preference: whole substring (best at a word start), then scattered letters.
function isWordStart(text, index) { return index === 0 || " -_.\\/".indexOf(text.charAt(index - 1)) >= 0; }
function score(query, text) {
    var q = String(query || "").toLowerCase().trim(), t = String(text || "").toLowerCase();
    if (q === "") return 0;
    var at = t.indexOf(q);
    if (at >= 0) return 1000 - at * 4 - (t.length - q.length) + (isWordStart(t, at) ? 100 : 0);
    var position = 0, total = 1, previous = -2;
    for (var i = 0; i < q.length; ++i) {
        var c = q.charAt(i);
        if (c === " ") continue;
        var found = t.indexOf(c, position);
        if (found < 0) return -1;
        total += (found === previous + 1 ? 8 : 1) + (isWordStart(t, found) ? 6 : 0);
        previous = found; position = found + 1;
    }
    return total;
}
// Entries that match, grouped in the order given by `groups`, best first inside each group.
function rank(entries, query, groups) {
    var empty = String(query || "").trim() === "";
    var scored = [];
    for (var i = 0; i < entries.length; ++i) {
        var e = entries[i];
        var s = empty ? 0 : Math.max(score(query, e.text), score(query, e.keywords || "") / 2);
        if (empty || s > 0) scored.push({entry: e, score: s, order: i});
    }
    scored.sort(function (a, b) {
        var ga = groups.indexOf(a.entry.group), gb = groups.indexOf(b.entry.group);
        return ga !== gb ? ga - gb : b.score !== a.score ? b.score - a.score : a.order - b.order;
    });
    return scored.map(function (s) { return s.entry; });
}
