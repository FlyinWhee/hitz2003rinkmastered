"""Put the website on Cloudflare: the files in site/ and the pictures they use, as a Worker with static files only.

    python scripts/site_cloudflare/deploy.py rinkmastered.example            build build/site-dist and deploy it
    python scripts/site_cloudflare/deploy.py rinkmastered.example --build    build only (look at it with any local server)

The domain must be in the Cloudflare account that `npx wrangler login` signed in to; its DNS record and certificate are
made by the deploy. www.<domain> goes to a second, tiny Worker that redirects to <domain>.
"""
import json
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'scripts'))
OUT = ROOT / 'build' / 'site-dist'
SOURCE_ONLY = {'_page.py', 'README.md', 'tune-lockup.html', 'improvements.md', 'media', '.gitignore', '__pycache__'}


def build():
    import site_pack
    subprocess.run([sys.executable, str(ROOT / 'site' / '_page.py')], check=True, stdout=subprocess.DEVNULL)
    shutil.rmtree(OUT, ignore_errors=True)
    shutil.copytree(ROOT / 'site', OUT / 'www', ignore=lambda d, names: SOURCE_ONLY & set(names))
    used = site_pack.used()
    missing = [n for n in used if not (ROOT / 'site' / 'media' / n).is_file()]
    if missing:
        sys.exit('missing pictures: ' + ', '.join(sorted(missing)))
    (OUT / 'www' / 'media').mkdir()
    for n in used:
        shutil.copy2(ROOT / 'site' / 'media' / n, OUT / 'www' / 'media' / n)
    files = [p for p in (OUT / 'www').rglob('*') if p.is_file()]
    print('%d files, %.1f MB in %s' % (len(files), sum(p.stat().st_size for p in files) / 1e6, OUT / 'www'))


def main():
    domain = sys.argv[1]
    build()
    date = '2026-12-01'
    (OUT / 'site.json').write_text(json.dumps({
        'name': 'rinkmastered-site', 'compatibility_date': date, 'workers_dev': False, 'preview_urls': False,
        'assets': {'directory': './www'}, 'routes': [{'pattern': domain, 'custom_domain': True}]}, indent=2))
    (OUT / 'redirect.js').write_text(
        "export default { fetch(r) { const u = new URL(r.url); u.protocol = 'https:'; u.host = '%s'; "
        "return Response.redirect(u.href, 301); } };\n" % domain)
    (OUT / 'www.json').write_text(json.dumps({
        'name': 'rinkmastered-www', 'main': './redirect.js', 'compatibility_date': date, 'workers_dev': False,
        'preview_urls': False, 'routes': [{'pattern': 'www.' + domain, 'custom_domain': True}]}, indent=2))
    if '--build' in sys.argv:
        return
    npx = shutil.which('npx')
    for cfg in ('site.json', 'www.json'):
        subprocess.run([npx, '--yes', 'wrangler@4', 'deploy', '--config', str(OUT / cfg)], check=True, cwd=OUT)


if __name__ == '__main__':
    main()
