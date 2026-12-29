#!/usr/bin/env python3
"""move tele-mobile to newer versions of tdesktop and tele.

  status        which versions are in, and which are out
  trial [TAG]   which files would conflict with a tdesktop release (default: the newest). changes nothing
  base          rebuild the `tele-base` branches from tele's patches
  merge         merge `tele-base` into the libraries and into the current branch. run it again after
                resolving conflicts in a library

`base` and `merge` only change your clone. push when it builds. docs/mobile.md explains the branches.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
WORK = ROOT / 'out' / 'update'
LIBS = WORK / 'libs.git'
UPSTREAM = 'https://github.com/telegramdesktop/tdesktop.git'
TELE = 'https://github.com/gettele/desktop.git'
LIBS_URL = 'https://github.com/kzorin52/tele-mobile-libs.git'
BASE = 'tele-base'


class Fail(Exception):
    pass


def git(repo, *args, check=True, stdin=None, env=None):
    result = subprocess.run(
        ['git', '-C', str(repo), *args], input=stdin, capture_output=True, text=True, errors='replace',
        env={**os.environ, **(env or {})})
    if check and result.returncode:
        raise Fail(f'git {" ".join(args[:3])} failed in {repo}:\n{(result.stderr or result.stdout).strip()}')
    return result.stdout.strip() if check else result


def version(tag):
    return tuple(int(part) for part in tag.lstrip('v').split('.'))


def newest_release():
    tags = re.findall(r'refs/tags/(v\d+\.\d+\.\d+)$', git(ROOT, 'ls-remote', '--tags', UPSTREAM), re.M)
    return max(tags, key=version)


def contained(rev):
    source = git(ROOT, 'show', f'{rev}:Telegram/SourceFiles/core/version.h')
    return 'v' + re.search(r'AppVersionStr = "([\d.]+)"', source)[1]


def fetch_release(tag):
    if git(ROOT, 'rev-parse', '-q', '--verify', f'{tag}^{{commit}}', check=False).returncode:
        shallow = ['--depth=1'] if git(ROOT, 'rev-parse', '--is-shallow-repository') == 'true' else []
        git(ROOT, 'fetch', '-q', '--no-recurse-submodules', '--no-tags', *shallow, UPSTREAM, f'refs/tags/{tag}:refs/tags/{tag}')


def submodules(repo, rev):
    if git(repo, 'cat-file', '-e', f'{rev}:.gitmodules', check=False).returncode:
        return {}
    result = {}
    for block in re.split(r'(?m)^\[submodule ', git(repo, 'show', f'{rev}:.gitmodules'))[1:]:
        fields = dict(re.findall(r'(?m)^\s*(\w+)\s*=\s*(.*?)\s*$', block))
        result[fields['path']] = fields['url']
    return result


def pointer(repo, rev, path):
    entry = git(repo, 'ls-tree', rev, '--', path).split()
    return entry[2] if entry and entry[1] == 'commit' else None


def libraries(rev):
    return [path for path, url in submodules(ROOT, rev).items() if url == LIBS_URL]


def prepare_libs():
    if not LIBS.is_dir():
        LIBS.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(['git', 'init', '-q', '--bare', str(LIBS)], check=True)
    git(LIBS, 'fetch', '-q', '--no-recurse-submodules', LIBS_URL, '+refs/heads/*:refs/remotes/origin/*')


def have(repo, commit):
    return git(repo, 'cat-file', '-e', f'{commit}^{{commit}}', check=False).returncode == 0


def conflicts(repo, base, ours, theirs):
    result = git(repo, 'merge-tree', '--write-tree', '--name-only', f'--merge-base={base}', ours, theirs, check=False)
    if result.returncode > 1:
        raise Fail(result.stderr.strip())
    return sorted(set(re.findall(r'^CONFLICT \((?!submodule).*?(?:in|deleted in|:) (\S+\.\S+)', result.stdout, re.M)))


def cmd_status(args):
    inside, newest = contained('HEAD'), newest_release()
    tele = git(ROOT, 'ls-remote', TELE, 'refs/heads/next').split()[0]
    used = re.search(r'gettele/desktop/tree/([0-9a-f]+)', git(ROOT, 'log', '--format=%B', base_ref()))
    print(f'tdesktop: {inside} is in, {newest} is out')
    print(f'tele: {used[1][:8] if used else "?"} is in, {tele[:8]} is out')


def base_ref():
    for ref in (f'refs/heads/{BASE}', f'refs/remotes/origin/{BASE}'):
        if not git(ROOT, 'rev-parse', '-q', '--verify', ref, check=False).returncode:
            return ref
    raise Fail(f'no {BASE} branch, run `git fetch origin {BASE}`')


def cmd_trial(args):
    tag, inside = args.tag or newest_release(), contained('HEAD')
    if version(tag) <= version(inside):
        print(f'{tag} is already in')
        return
    fetch_release(tag)
    fetch_release(inside)
    prepare_libs()
    found = {'tdesktop': conflicts(ROOT, f'{inside}^{{commit}}', 'HEAD', f'{tag}^{{commit}}')}
    upstream = submodules(ROOT, f'{tag}^{{commit}}')
    for path in libraries('HEAD'):
        old, new = pointer(ROOT, f'{inside}^{{commit}}', path), pointer(ROOT, f'{tag}^{{commit}}', path)
        if not new or old == new:
            continue
        for commit in (old, new):
            if not have(LIBS, commit):
                git(LIBS, 'fetch', '-q', '--no-recurse-submodules', '--no-tags', upstream[path], commit)
        found[path] = conflicts(LIBS, old, pointer(ROOT, 'HEAD', path), new)
    total = sum(map(len, found.values()))
    print(f'{inside} -> {tag}: {total} file(s) would conflict')
    for name, files in found.items():
        for file in files:
            print(f'- {name}: {file}')


def copy_objects(source, target, old, new):
    listed = subprocess.run(
        ['git', '-C', str(source), 'rev-list', '--objects', f'{old}..{new}'], capture_output=True, check=True).stdout
    names = b'\n'.join(line.split(b' ')[0] for line in listed.splitlines()) + b'\n'
    pack = subprocess.run(
        ['git', '-C', str(source), 'pack-objects', '--stdout', '-q'], input=names, capture_output=True, check=True)
    subprocess.run(
        ['git', '-C', str(target), 'index-pack', '--stdin'], input=pack.stdout, capture_output=True, check=True)


def point_to_libs(text, paths):
    result = []
    for block in re.split(r'(?m)(?=^\[submodule )', text):
        path = re.search(r'(?m)^\s*path = (.*?)\s*$', block)
        if path and path[1] in paths:
            block = re.sub(r'(?m)^(\s*url = ).*$', lambda m: m[1] + LIBS_URL, block).rstrip('\n') + '\n'
            if 'shallow = ' not in block:
                block += '\tshallow = true\n'
        result.append(block)
    return ''.join(result)


def changed_tree(repo, tree, moved):
    if not moved:
        return git(repo, 'rev-parse', f'{tree}^{{tree}}')
    index = {'GIT_INDEX_FILE': str(WORK / 'index')}
    Path(index['GIT_INDEX_FILE']).unlink(missing_ok=True)
    git(repo, 'read-tree', tree, env=index)
    text = point_to_libs(git(repo, 'show', f'{tree}:.gitmodules') + '\n', moved)
    blob = git(repo, 'hash-object', '-w', '--stdin', stdin=text)
    git(repo, 'update-index', '--cacheinfo', f'100644,{blob},.gitmodules', env=index)
    for path, commit in moved.items():
        git(repo, 'update-index', '--cacheinfo', f'160000,{commit},{path}', env=index)
    return git(repo, 'write-tree', env=index)


def snapshot(repo, tree, parents, message):
    known = [parent for parent in parents if parent]
    known = [p for i, p in enumerate(known) if not any(
        i != j and git(repo, 'merge-base', '--is-ancestor', p, other, check=False).returncode == 0
        for j, other in enumerate(known))]
    if len(known) == 1 and git(repo, 'rev-parse', f'{known[0]}^{{tree}}') == tree:
        return known[0]
    return git(repo, 'commit-tree', tree, *(x for p in known for x in ('-p', p)), '-m', message)


def cmd_base(args):
    tele, tree = WORK / 'tele', WORK / 'tdesktop'
    if not tele.is_dir():
        tele.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(['git', 'clone', '-q', TELE, str(tele)], check=True)
    git(tele, 'fetch', '-q', '--no-recurse-submodules', '--tags', 'origin')
    remote = f'origin/{args.tele}'
    known = git(tele, 'rev-parse', '-q', '--verify', remote, check=False).returncode == 0
    revision = git(tele, 'rev-parse', f'{remote if known else args.tele}^{{commit}}')
    git(tele, 'checkout', '-q', '--detach', '-f', revision)
    tag, previous = (tele / 'UPSTREAM').read_text().strip(), git(ROOT, 'rev-parse', base_ref())
    if version(tag) < version(contained(previous)):
        raise Fail(f"tele is still on {tag}, {BASE} is already on {contained(previous)}. "
                   'wait for tele, or merge the release into the branch by hand (docs/mobile.md)')

    print(f'applying tele {revision[:8]} to {tag}')
    shutil.rmtree(tree, ignore_errors=True)
    subprocess.run(
        ['git', '-c', 'advice.detachedHead=false', 'clone', '-q', '--depth', '1', '--branch', tag, '-j', '8',
         '--recurse-submodules', '--shallow-submodules', UPSTREAM, str(tree)], check=True)
    identity = {'GIT_COMMITTER_NAME': 'tele-base', 'GIT_COMMITTER_EMAIL': 'tele-base@localhost'}
    if subprocess.run([sys.executable, 'tele.py', '--tdesktop', str(tree), 'apply'], cwd=tele,
                      env={**os.environ, **identity}, stdout=subprocess.DEVNULL).returncode:
        raise Fail("tele's patches don't apply")

    prepare_libs()
    fetch_release(tag)
    message = f"chore: tele {revision[:8]} on tdesktop {tag[1:]}\n\ntele's patches from https://github.com/gettele/desktop/tree/{revision}"
    groups = {str(p.parent.relative_to(tele / 'patches')) for p in (tele / 'patches').rglob('*.patch')} - {'tdesktop'}
    known = set(git(tree, 'submodule', '--quiet', 'foreach', '--recursive', 'echo $displaypath').splitlines())
    needed = {path for path in known if any(g == path or g.startswith(path + '/') for g in groups)}
    owners = {path: max((p for p in known if path.startswith(p + '/')), key=len, default='') for path in needed}
    done = {}
    for path in sorted(needed, key=len, reverse=True):
        owner = owners[path]
        inner, parent = path[len(owner):].lstrip('/'), tree / owner
        pin = pointer(parent, 'HEAD', inner)
        git(LIBS, 'fetch', '-q', '--no-recurse-submodules', '--no-tags', submodules(parent, 'HEAD')[inner], pin)
        head = git(tree / path, 'rev-parse', 'HEAD')
        if head != pin:
            copy_objects(tree / path, LIBS, pin, head)
        moved = {p[len(path) + 1:]: commit for p, commit in done.items() if owners[p] == path}
        name = Path(path).name
        before = git(LIBS, 'rev-parse', '-q', '--verify', f'refs/remotes/origin/{name}/{BASE}', check=False).stdout.strip()
        done[path] = snapshot(LIBS, changed_tree(LIBS, head, moved), [before, pin], message)
        git(LIBS, 'update-ref', f'refs/heads/{name}/{BASE}', done[path])
        print(f'{path}: {done[path][:8]}')

    head = git(tree, 'rev-parse', 'HEAD')
    copy_objects(tree, ROOT, f'{tag}^{{commit}}', head)
    direct = {path: commit for path, commit in done.items() if not owners[path]}
    commit = snapshot(ROOT, changed_tree(ROOT, head, direct), [previous, git(ROOT, 'rev-parse', f'{tag}^{{commit}}')], message)
    git(ROOT, 'update-ref', f'refs/heads/{BASE}', commit)
    shutil.rmtree(tree, ignore_errors=True)
    print(f'{BASE}: {commit[:8]}\nnext: update.py merge')


def cmd_merge(args):
    merging = git(ROOT, 'rev-parse', '-q', '--verify', 'MERGE_HEAD', check=False).stdout.strip()
    target = merging or git(ROOT, 'rev-parse', args.source or base_ref())
    if not merging and git(ROOT, 'status', '--porcelain', '--untracked-files=no', '--ignore-submodules=all'):
        raise Fail('commit or stash your changes first')
    prepare_libs()
    start, blocked, merged = git(ROOT, 'merge-base', 'HEAD', target), [], []
    urls = submodules(ROOT, target)
    for path in libraries('HEAD'):
        old, new = pointer(ROOT, start, path), pointer(ROOT, target, path)
        if not new or old == new:
            continue
        repo, name = ROOT / path, Path(path).name
        if have(repo, new) and not git(repo, 'merge-base', '--is-ancestor', new, 'HEAD', check=False).returncode:
            merged.append(path)
            continue
        if (repo / '.git').is_file() and git(repo, 'rev-parse', '--is-shallow-repository') == 'true':
            git(repo, 'fetch', '-q', '--no-recurse-submodules', '--unshallow', LIBS_URL, f'refs/heads/{name}/mobile')
        for source in (str(LIBS), urls[path]):
            if not have(repo, new):
                git(repo, 'fetch', '-q', '--no-recurse-submodules', '--no-tags', source, new, check=False)
        if not git(repo, 'branch', '--show-current'):
            git(repo, 'checkout', '-q', '-B', 'mobile')
        result = git(repo, 'merge', '--no-ff', '-m', args.message, new, check=False)
        if result.returncode:
            blocked.append(path)
            files = git(repo, 'diff', '--name-only', '--diff-filter=U').split()
            print(f'{path}: ' + (f'{len(files)} conflict(s)\n  ' + '\n  '.join(files) if files else result.stderr.strip()))
        else:
            merged.append(path)
            print(f'{path}: merged')
    if not merging:
        git(ROOT, 'merge', '--no-ff', '--no-commit', target, check=False)
    for path in merged:
        git(ROOT, 'update-index', '--cacheinfo', f'160000,{git(ROOT / path, "rev-parse", "HEAD")},{path}')
    left = [f for f in git(ROOT, 'diff', '--name-only', '--diff-filter=U').split('\n') if f and f not in blocked]
    if left:
        print(f'tdesktop: {len(left)} conflict(s)\n  ' + '\n  '.join(left))
    if blocked:
        print('resolve and commit the libraries, then run `update.py merge` again')
    print(f'then: git submodule update --init --recursive, build, git commit -m "{args.message}"')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest='command', required=True)
    commands.add_parser('status').set_defaults(run=cmd_status)
    trial = commands.add_parser('trial')
    trial.add_argument('tag', nargs='?')
    trial.set_defaults(run=cmd_trial)
    base = commands.add_parser('base')
    base.add_argument('--tele', default='next', help="branch, tag or commit of tele (default: next)")
    base.set_defaults(run=cmd_base)
    merge = commands.add_parser('merge')
    merge.add_argument('source', nargs='?', help=f'default: {BASE}')
    merge.add_argument('--message', default='chore: update tdesktop and tele')
    merge.set_defaults(run=cmd_merge)
    args = parser.parse_args()
    try:
        args.run(args)
    except Fail as error:
        print(f'update: {error}', file=sys.stderr)
        sys.exit(1)


if __name__ == '__main__':
    main()
