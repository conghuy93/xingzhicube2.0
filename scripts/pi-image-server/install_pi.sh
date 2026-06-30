#!/usr/bin/env bash
# Cai dat miniZ Image Server thanh dich vu systemd tren Raspberry Pi.
# Tu dong nhan dien user va duong dan hien tai.
set -e

DIR="$(cd "$(dirname "$0")" && pwd)"
USER_NAME="$(whoami)"
PY="$DIR/venv/bin/python"

echo "==> Thu muc: $DIR"
echo "==> User:    $USER_NAME"

# Tao venv neu chua co
if [ ! -x "$PY" ]; then
    echo "==> Tao virtualenv..."
    python3 -m venv "$DIR/venv"
    "$DIR/venv/bin/pip" install --upgrade pip -q
    "$DIR/venv/bin/pip" install -r "$DIR/requirements.txt"
fi

# Tao file service
SERVICE=/etc/systemd/system/minizimg.service
echo "==> Ghi $SERVICE"
sudo tee "$SERVICE" > /dev/null <<EOF
[Unit]
Description=miniZ Image Server (tim & hien thi anh cho miniZdog)
After=network-online.target
Wants=network-online.target

[Service]
Type=simple
User=$USER_NAME
WorkingDirectory=$DIR
ExecStart=$PY $DIR/app.py
Restart=always
RestartSec=5

[Install]
WantedBy=multi-user.target
EOF

echo "==> Kich hoat dich vu..."
sudo systemctl daemon-reload
sudo systemctl enable minizimg
sudo systemctl restart minizimg
sleep 3
sudo systemctl --no-pager status minizimg || true
echo "==> Xong. IP Pi:"
hostname -I
