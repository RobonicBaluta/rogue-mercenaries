#!/usr/bin/env bash
# Rogue Launcher's server on the Oracle VM, next to the Discord bot: `bash server/launcher/deploy.sh` from the repo.
# Safe to run again: it sets up what is missing (Caddy for HTTPS, the rm-launcher service, /srv/rm-launcher, the
# firewall's ports 80/443 kept over a reboot, /etc/rm-launcher.env), sends server.mjs, lib.mjs and boards.mjs to /opt/rm-launcher
# and restarts the service.
#
# Secrets never travel on a command line and never sit in the repo: the Discord bot token is the bot's own, read by the
# service from /etc/rm-bot.env; the desk's key is G:/Projects/re5modbot/rm_launcher_desk_key.txt (made here when
# missing) and only its SHA-256 goes to the VM. The versions and files themselves go up with tools/launcher/publish.py.
#
# The VM's cloud firewall (Oracle's security list) must let TCP 80 and 443 in for HTTPS to start: Caddy gets the
# certificates on its own once they are open, and keeps trying until then. Two addresses: the IP itself (Let's Encrypt's
# short-lived IP certificate: no DNS to block) and a name for it (nip.io). sslip.io was the first name: Romania's ISPs
# answer it with a block page (2026-12-17).
set -euo pipefail
cd "$(dirname "$0")"
HOST="${RL_HOST:-ubuntu@152.70.9.24}"
KEY="${RL_KEY:-G:/Projects/re5modbot/oracle_ssh_key}"
DESK_KEY_FILE="${RL_DESK_KEY_FILE:-G:/Projects/re5modbot/rm_launcher_desk_key.txt}"
IP="${RL_IP:-152.70.9.24}"
NAME="${RL_NAME:-152-70-9-24.nip.io}"
SSH=(ssh -i "$KEY" -o BatchMode=yes -o ConnectTimeout=20 "$HOST")
quiet() { grep -v "post-quantum\|store now\|server may need\|openssh.com/pq" >&2 || true; }

if [ ! -s "$DESK_KEY_FILE" ]; then
  python -c "import secrets; print(secrets.token_hex(32))" > "$DESK_KEY_FILE"
  echo "› made the desk's key: $DESK_KEY_FILE"
fi
DESK_SHA=$(python -c "import hashlib,sys; print(hashlib.sha256(open(sys.argv[1]).read().strip().encode()).hexdigest())" "$DESK_KEY_FILE")

# 1. Set up (each step only does something when it is missing or changed). The env file comes over stdin.
printf '%s\n' "RL_CLIENT_ID=1573995538787860511" "RL_GUILD=1573994989816381571" "RL_TESTER_ROLE=1574002614826172458" \
  "RL_NEWS_CHANNEL=1574002633193029804" "RL_PUBLIC_URL=https://$IP,https://$NAME" "RL_DATA=/srv/rm-launcher" "RL_PORT=8790" \
  "RL_DESK_KEY_SHA=$DESK_SHA" | "${SSH[@]}" "set -e
  sudo install -m 600 -o root -g root /dev/stdin /etc/rm-launcher.env
  id rmbot >/dev/null 2>&1 || { echo 'no rmbot user: provision the Discord bot first'; exit 1; }

  # The files: channels.json, versions/ and blobs/ are written by the publisher (ubuntu over ssh); state/ (sign-ins,
  # check-ins) by the service only.
  sudo mkdir -p /srv/rm-launcher/versions /srv/rm-launcher/blobs /srv/rm-launcher/state /opt/rm-launcher
  sudo chown ubuntu:ubuntu /srv/rm-launcher /srv/rm-launcher/versions /srv/rm-launcher/blobs
  sudo chown rmbot:rmbot /srv/rm-launcher/state && sudo chmod 700 /srv/rm-launcher/state
  [ -f /srv/rm-launcher/channels.json ] || echo '{\"public\":[],\"tester\":[],\"mods\":[]}' > /srv/rm-launcher/channels.json

  # Ports 80 and 443 through the VM's own firewall, before its final REJECT, and kept over a reboot.
  for p in 80 443; do
    sudo iptables -C INPUT -p tcp -m state --state NEW -m tcp --dport \$p -j ACCEPT 2>/dev/null ||
      sudo iptables -I INPUT 5 -p tcp -m state --state NEW -m tcp --dport \$p -j ACCEPT
  done
  sudo grep -q -- '--dport 443 -j ACCEPT' /etc/iptables/rules.v4 || { sudo netfilter-persistent save >/dev/null 2>&1 && echo '› firewall saved'; }

  # Caddy (its own apt repository: Ubuntu 20.04 has none) in front of the service, HTTPS by itself.
  if ! command -v caddy >/dev/null; then
    echo '› installing Caddy'
    sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq debian-keyring debian-archive-keyring apt-transport-https curl gnupg >/dev/null
    curl -1sLf https://dl.cloudsmith.io/public/caddy/stable/gpg.key | sudo gpg --batch --yes --dearmor -o /usr/share/keyrings/caddy-stable-archive-keyring.gpg
    curl -1sLf https://dl.cloudsmith.io/public/caddy/stable/debian.deb.txt | sudo tee /etc/apt/sources.list.d/caddy-stable.list >/dev/null
    sudo apt-get update -qq >/dev/null && sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq caddy >/dev/null
  fi
  # default_sni: a browser (or Windows) connecting to the bare IP sends no name, and Oracle hands the VM its private
  # address, so Caddy would have no certificate to pick: the IP's is the default.
  printf '{\n\tdefault_sni %s\n}\n%s {\n\ttls {\n\t\tissuer acme {\n\t\t\tprofile shortlived\n\t\t}\n\t}\n\treverse_proxy 127.0.0.1:8790\n}\n%s {\n\treverse_proxy 127.0.0.1:8790\n}\n' '$IP' '$IP' '$NAME' \
    | sudo tee /etc/caddy/Caddyfile.new >/dev/null
  if ! sudo cmp -s /etc/caddy/Caddyfile.new /etc/caddy/Caddyfile; then
    sudo mv /etc/caddy/Caddyfile.new /etc/caddy/Caddyfile && sudo systemctl reload-or-restart caddy && echo '› Caddy set to $IP and $NAME'
  else sudo rm /etc/caddy/Caddyfile.new; fi

  sudo tee /etc/systemd/system/rm-launcher.service.new >/dev/null <<'UNIT'
[Unit]
Description=Rogue Launcher's server (versions, files, Discord sign-in, news)
Wants=network-online.target
After=network-online.target
StartLimitIntervalSec=0

[Service]
Type=simple
User=rmbot
Group=rmbot
WorkingDirectory=/opt/rm-launcher
# The bot's token (DISCORD_TOKEN): the same bot reads roles and #announcements for the launcher.
EnvironmentFile=/etc/rm-bot.env
EnvironmentFile=/etc/rm-launcher.env
Environment=NODE_ENV=production
ExecStart=/opt/node/bin/node server.mjs
Restart=always
RestartSec=5
MemoryMax=200M
NoNewPrivileges=true
ProtectSystem=strict
ReadWritePaths=/srv/rm-launcher/state
ProtectHome=true
PrivateTmp=true
PrivateDevices=true
ProtectKernelTunables=true
ProtectKernelModules=true
ProtectControlGroups=true
RestrictSUIDSGID=true
LockPersonality=true
RestrictAddressFamilies=AF_INET AF_INET6 AF_UNIX

[Install]
WantedBy=multi-user.target
UNIT
  if ! sudo cmp -s /etc/systemd/system/rm-launcher.service.new /etc/systemd/system/rm-launcher.service; then
    sudo mv /etc/systemd/system/rm-launcher.service.new /etc/systemd/system/rm-launcher.service
    sudo systemctl daemon-reload && sudo systemctl enable rm-launcher >/dev/null 2>&1 && echo '› rm-launcher.service set'
  else sudo rm /etc/systemd/system/rm-launcher.service.new; fi" 2> >(quiet)

# 2. The code, then a restart and the service's first lines.
echo "› sending the server to $HOST"
tar -cf - server.mjs lib.mjs boards.mjs | "${SSH[@]}" 'set -e
  sudo rm -rf /tmp/rl-new && sudo mkdir -p /tmp/rl-new && sudo tar -xf - -C /tmp/rl-new
  sudo cp /tmp/rl-new/server.mjs /tmp/rl-new/lib.mjs /tmp/rl-new/boards.mjs /opt/rm-launcher/ && sudo rm -rf /tmp/rl-new
  sudo chown -R root:root /opt/rm-launcher && sudo chmod 644 /opt/rm-launcher/*.mjs
  sudo systemctl restart rm-launcher
  for i in $(seq 1 15); do sudo journalctl -u rm-launcher --since "-20s" --no-pager -o cat | grep -qE "launcher server on|missing|Error" && break; sleep 1; done
  echo "› rm-launcher $(systemctl is-active rm-launcher), caddy $(systemctl is-active caddy)"
  sudo journalctl -u rm-launcher --since "-20s" --no-pager -o cat | tail -4
  curl -s -m 5 http://127.0.0.1:8790/api/latest | head -c 300; echo' 2> >(quiet)
