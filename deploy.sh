#!/usr/bin/env bash
set -euo pipefail

ECS_HOST="${1:-root@47.105.98.170}"
REMOTE_DIR="/usr/share/nginx/html"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo "==> [1/3] 正在检查并初始化 ECS (${ECS_HOST}) 上的 Nginx 环境..."
ssh -o StrictHostKeyChecking=no "${ECS_HOST}" '
  if ! command -v nginx >/dev/null 2>&1; then
    dnf install -y nginx || yum install -y nginx
  fi
  mkdir -p /usr/share/nginx/html
  systemctl enable nginx
'

echo "==> [2/3] 正在上传「溯鲸万象」首页静态文件到 ${ECS_HOST}:${REMOTE_DIR} ..."
scp -o StrictHostKeyChecking=no \
  "${SCRIPT_DIR}/index.html" \
  "${SCRIPT_DIR}/styles.css" \
  "${SCRIPT_DIR}/app.js" \
  "${ECS_HOST}:${REMOTE_DIR}/"

echo "==> [3/3] 正在配置 Gzip 压缩并重启 Nginx ..."
ssh -o StrictHostKeyChecking=no "${ECS_HOST}" '
  cat > /etc/nginx/conf.d/sujingwanxiang.conf << "EOF"
gzip on;
gzip_min_length 1k;
gzip_comp_level 6;
gzip_types text/plain text/css application/javascript application/json image/svg+xml;
EOF
  nginx -t && systemctl restart nginx
'

echo "✅ 部署完成！请在放行安全组 80 端口后访问: http://47.105.98.170/"
