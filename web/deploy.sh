#!/bin/sh
# 드라이버를 빌드해 웹 페이지에 넣고 gh-pages 브랜치로 배포한다. 저장소 어디서 실행해도 된다.
set -e
cd "$(git rev-parse --show-toplevel)"
make -C driver
base64 < driver/build/driver.elf | tr -d '\n' > web/driver.elf.txt
git fetch -q origin gh-pages
tmp=$(mktemp -d)
git worktree add -q --detach "$tmp" origin/gh-pages
trap 'git worktree remove --force "$tmp"' EXIT
(cd "$tmp" && git rm -rfq . )
cp -r web/. "$tmp/"
rm -f "$tmp/deploy.sh" "$tmp/README.md"
touch "$tmp/.nojekyll"
cd "$tmp"
git add -A
if git diff --cached --quiet; then echo "바뀐 내용이 없습니다"; exit 0; fi
git commit -q -m "Deploy web demo"
git push origin HEAD:gh-pages
