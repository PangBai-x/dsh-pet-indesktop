# -*- coding: utf-8 -*-
"""台账生成器：只手写归档卷 docs/fork-deltas-archive.md，下面两处都从它生成。

  1. docs/fork-deltas.md 里 <!-- ledger:index:start/end --> 之间：按轮次的目录（一个主题 = 一轮）
  2. 归档卷开头 <!-- ledger:timeline:start/end --> 之间：按日期的时间线（一段一行；查旧 D 编号属于哪一轮用）

归档卷结构：
    ## ▌分区名
    ### ▌R<n> · 主题标题                      ← 轮次条目；R 是轮次号，必须从 1 起连续，开新主题 = 最大轮次 + 1
    **D<n>（日期，侧）：标题** …               ← 带历史 D 编号的一段：一共 170 段，已封存，不会再增加
    **R<n> / <日期> 追加：标题**。正文          ← 追加到某一轮的改动：不占号，n 必须等于所在轮次号
每一段都必须以编号标题开头，否则报错。

时间线里一段的名字：首段只用编号（`D89`）；同编号第 2 段起是「D89 补记 · 标题」，追加是「R23 / 12-12 · 标题」。
名字在全表里唯一——补记 / 追加取不到标题、或者重名，都报错。
时间线的「版本」列：旧标题里的 whale.N，或追加标题里写了的版本号（whale.N / v4.4.N）；没写记 —。

用法（在仓库根目录跑）：
    python scripts/ledger_index.py          # 重新生成目录与时间线
    python scripts/ledger_index.py --check  # 只校验：结构不合法，或任一处与归档卷对不上 → 退出码 1
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ARC = os.path.join(ROOT, 'docs', 'fork-deltas-archive.md')
IDX = os.path.join(ROOT, 'docs', 'fork-deltas.md')
START, END = '<!-- ledger:index:start -->', '<!-- ledger:index:end -->'
TSTART, TEND = '<!-- ledger:timeline:start -->', '<!-- ledger:timeline:end -->'

AREA = re.compile(r'^## ▌(.+)$')
TOPIC = re.compile(r'^### ▌R(\d+) · (.+)$')
ENTRY_APPEND = re.compile(r'^\*\*R(\d+) / (\d{4}-\d{2}-\d{2}) 追加：(.+?)\*\*')
ENTRY = re.compile(r'^(?:### D(\d+) · |## D(\d+)（|\*\*D(\d+)(?![0-9]))')
BOLD = re.compile(r'^\*\*(.*?)\*\*')
DATE = re.compile(r'\d{4}-\d{2}-\d{2}')
VERSION = re.compile(r'whale\.(\d+)')
VERSION_IN_TITLE = re.compile(r'v?4\.4\.0-whale\.(\d+)|v?4\.4\.(\d+)')  # 追加标题里的版本号：旧写法 whale.N，2026-12-14 起 v4.4.N
FROZEN = 190  # D 编号冻结在这里：之后的新改动一律写成「R<n> / 日期 追加」，不再领 D 编号
SEALED = 170  # 带 D 编号的段就这 170 段：往旧编号下续写「补记」也不行，新改动只能是追加


def load(p):
    raw = open(p, 'rb').read().decode('utf-8')
    nl = '\r\n' if '\r\n' in raw else '\n'
    return raw.split(nl), nl


def legacy_title(line):
    """带旧编号的段：这一段的标题，取标题行里的原文（可以照着在归档卷里搜）。历史写法有三种：
    「编号（备注）：标题」取「）：」之后；「编号（备注）——标题」取「——」之后；只有一句引导语的（粗体，或
    `### D<n> · 一句话（备注）`）取括号备注之前的那一句。个别首段的标题行本身没写标题，返回空串——首段不靠标题区分。"""
    if line.startswith('### '):
        m = re.match(r'^### D\d+ · (.+?)（', line)
        return m.group(1).strip() if m else ''
    b = BOLD.match(line)
    text = b.group(1) if b else line
    for sep in ('）：', '——'):
        if sep in text:
            return text.split(sep, 1)[1].strip()
    return text.split('（', 1)[0].strip()


def seg_name(seg):
    """这一段在时间线里的名字：首段只用编号；同编号第 2 段起是「D89 补记 · 标题」，追加是「R23 / 12-12 · 标题」。"""
    label, date, _ver, title, append, k = seg
    if append:
        return 'R%s / %s · %s' % (label[1:], date[5:], title)
    return label + (' 补记 · ' + title if k > 1 else '')


def parse(lines):
    """→ [(分区名, [[轮次号, 主题标题, [段标签], [段日期], [(标签, 日期, 版本, 标题, 是否追加, 第几段)], …]), …]；结构不对抛 ValueError。"""
    areas, area, topic, need_heading, owner, seen = [], None, None, False, {}, {}
    for n, line in enumerate(lines, 1):
        if not line.strip():
            continue
        if line.strip() == '---':
            need_heading = True
            continue
        m = AREA.match(line)
        if m:
            area, topic, need_heading = (m.group(1), []), None, True
            areas.append(area)
            continue
        m = TOPIC.match(line)
        if m:
            if area is None:
                raise ValueError('第 %d 行：轮次条目出现在第一个分区之前' % n)
            topic = [int(m.group(1)), m.group(2).strip(), [], [], []]
            area[1].append(topic)
            need_heading = True
            continue
        m = ENTRY_APPEND.match(line)
        append = bool(m)
        if not m:
            m = ENTRY.match(line)
        if m:
            if topic is None:
                raise ValueError('第 %d 行：一段改动不在任何轮次条目里' % n)
            if append:
                title = m.group(3).strip()
                v = VERSION_IN_TITLE.findall(title)  # 标题里写了版本号才有；写了几个取最后一个
                ver = ('whale.%s' % v[-1][0] if v[-1][0] else 'v4.4.%s' % v[-1][1]) if v else None
                label, date = 'R%s' % m.group(1), m.group(2)
                if topic[0] != int(m.group(1)):
                    raise ValueError('第 %d 行：追加写的 R%s 必须等于它所在轮次的编号 R%d' % (n, m.group(1), topic[0]))
            else:
                num = int(next(g for g in m.groups() if g))
                if num > FROZEN:
                    raise ValueError('第 %d 行：D 编号已冻结在 D%d，不要再领 D%d——新改动写进所属轮次，'
                                     '标题用 **R<n> / <日期> 追加：标题**' % (n, FROZEN, num))
                d, v = DATE.search(line), VERSION.search(line)
                label, date, ver, title = 'D%d' % num, (d.group(0) if d else None), ('whale.%s' % v.group(1) if v else None), legacy_title(line)
            k = seen[label] = seen.get(label, 0) + 1
            if owner.setdefault(label, topic[0]) != topic[0]:
                raise ValueError('第 %d 行：%s 同时出现在 R%d 和 R%d 里' % (n, label, owner[label], topic[0]))
            if not title and (append or k > 1):
                raise ValueError('第 %d 行：%s%s没有标题——时间线靠标题区分同编号的各段，补记和追加都得有'
                                 % (n, label, ' 的追加' if append else ' 的第 %d 段' % k))
            topic[2].append(label)
            if date:
                topic[3].append(date)
            topic[4].append((label, date, ver, title, append, k))
            need_heading = False
            continue
        # 写坏的标题行不能当成正文吞掉（那一笔改动会从时间线上消失）
        if line.startswith('### ▌'):
            raise ValueError('第 %d 行：轮次标题要写成 ### ▌R<n> · 标题（D 编号已冻结，不再有 ▌D<n>）' % n)
        if re.match(r'^\*\*R\d', line):
            raise ValueError('第 %d 行：追加的标题行要写成 **R<n> / <日期> 追加：标题**' % n)
        if need_heading and area is not None:
            raise ValueError('第 %d 行：分隔线 / 轮次标题之后必须是一段的编号标题，实际是「%s」' % (n, line[:40]))
    rounds = sorted(t[0] for _, ts in areas for t in ts)
    if rounds != list(range(1, len(rounds) + 1)):
        raise ValueError('轮次号必须从 1 起连续、不重复，实际是 %s' % rounds)
    for _, ts in areas:
        for t in ts:
            if not t[2]:
                raise ValueError('R%d 底下没有任何一段' % t[0])
    n_old = sum(1 for _, ts in areas for t in ts for s in t[4] if not s[4])
    if n_old != SEALED:
        raise ValueError('带 D 编号的段应当是 %d 段，实际 %d 段——D 编号已冻结，往旧编号下续写也不行，'
                         '新改动只能写成 **R<n> / <日期> 追加：标题**' % (SEALED, n_old))
    names = [seg_name(s) for _, ts in areas for t in ts for s in t[4]]
    dup = sorted({n for n in names if names.count(n) > 1})
    if dup:
        raise ValueError('时间线里这些名字重复，分不清是哪一段：%s' % '、'.join(dup))
    return areas


def span(dates):
    ds = sorted(set(dates))
    if not ds:
        return '—'
    lo, hi = ds[0], ds[-1]
    if lo == hi:
        return lo[5:]
    return '%s ~ %s' % (lo[5:], hi[5:] if hi[:4] == lo[:4] else hi)


def render(areas):
    """目录：一轮一行，只列 轮次 / 日期 / 主题 / 段数，分区内按轮次升序。旧 D 编号不在这里罗列——按编号查去时间线。"""
    out, n_topics, n_entries = [], 0, 0
    for name, topics in areas:
        out += ['### ' + name, '', '| 轮次 | 日期 | 主题 | 段数 |', '|---|---|---|---|']
        for key, title, labels, ds, _segs in sorted(topics, key=lambda t: t[0]):
            out.append('| R%d | %s | %s | %d |' % (key, span(ds), title.replace('|', '\\|'), len(labels)))
            n_topics += 1
            n_entries += len(labels)
        out.append('')
    out.append('共 **%d 轮**、%d 段；下一轮是 R%d。' % (n_topics, n_entries, n_topics + 1))
    return out


def timeline(areas):
    """按日期的时间线：一段一行，同一天按归档卷里的先后；名字见 seg_name，必须全表唯一（parse 已校验）。
    没写日期的段沿用同编号首段的日期。"""
    rows, i = [], 0
    for _, topics in areas:
        for key, title, _labels, _ds, segs in topics:
            for seg in segs:
                i += 1
                date = seg[1] or next((s[1] for s in segs if s[0] == seg[0] and not s[4] and s[1]), None)
                rows.append((date or '9999', i, seg_name(seg).replace('|', '\\|'), key, title, seg[2]))
    rows.sort(key=lambda r: (r[0], r[1]))
    out = ['## 按编号时间线', '',
           '共 %d 段，按日期排。「版本」只认标题里写了的：旧标题里的 `whale.N`（2026-12-14 起的写法是 `v4.4.N`，对照 `whale.N` = `v4.4.N`）；'
           '标题里没写的（插件 / 文档侧改动，或追加时没把版本写进标题）记 —。' % len(rows),
           '「所属轮次」= 这一段在归档卷里所在的 `### ▌R<n>` 条目。首段只用编号；「补记」「追加」的行在名字后面带这一段的标题'
           '（标题行里的原文，可以照着搜），名字全表唯一。',
           '', '| 编号 | 日期 | 所属轮次 | 版本 |', '|---|---|---|---|']
    for date, _i, name, key, title, ver in rows:
        out.append('| %s | %s | R%d %s | %s |' % (
            name, '—' if date == '9999' else date, key, title.replace('|', '\\|'), ver or '—'))
    return out


def sync(path, block, start, end):
    """把 path 里 start / end 标记之间的内容换成 block；一致返回 True，不一致时 --check 返回 False、否则写回。"""
    lines, nl = load(path)
    if start not in lines or end not in lines:
        sys.exit('%s 里找不到 %s / %s 标记' % (path, start, end))
    s, e = lines.index(start), lines.index(end)
    if lines[s + 1:e] == block:
        return True
    if '--check' in sys.argv:
        return False
    lines[s + 1:e] = block
    open(path, 'w', encoding='utf-8', newline='').write(nl.join(lines))
    return True


def main():
    sys.stdout.reconfigure(errors='replace')
    areas = parse(load(ARC)[0])
    ok_index = sync(IDX, render(areas), START, END)
    ok_timeline = sync(ARC, timeline(areas), TSTART, TEND)
    if ok_index and ok_timeline:
        print('目录与时间线均与归档卷一致：%d 轮、%d 段' % (
            sum(len(ts) for _, ts in areas), sum(len(t[2]) for _, ts in areas for t in ts)))
        return 0
    print('%s：目录%s、时间线%s' % ('不一致' if '--check' in sys.argv else '已重新生成',
                              '一致' if ok_index else '已更新', '一致' if ok_timeline else '已更新'))
    return 1 if '--check' in sys.argv else 0


if __name__ == '__main__':
    sys.exit(main())
