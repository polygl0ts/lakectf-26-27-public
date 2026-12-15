from flask import Flask, session, request, redirect, render_template, flash
from flask_session import Session
from hurry.filesize import alternative, size
from cachelib import SimpleCache
from pathlib import Path
import subprocess
import signal
import time
import os

app = Flask(__name__)

app.config['SESSION_TYPE'] = 'cachelib'
app.config['SESSION_CACHELIB'] = SimpleCache()  # in-memory
Session(app)

ARCHIVE_DIR = 'archive'

# Download budget of one instance. Every team's instance shares the VM's disk, and wget can write
# anywhere the user can, so the budget counts all of those places.
MAX_DOWNLOAD_BYTES = 64 * 1024 * 1024
WRITABLE_DIRS = (os.path.abspath(ARCHIVE_DIR), '/home/user', '/tmp', '/var/tmp', '/run/lock')


def downloaded_bytes():
    total = 0
    for top in WRITABLE_DIRS:
        for root, _, files in os.walk(top):
            for name in files:
                try:
                    total += os.lstat(os.path.join(root, name)).st_size
                except OSError:
                    pass
    return total


def du(directory):
    return sum(
        file.stat().st_size
        for file in Path(directory).rglob('*')
        if file.is_file()
    )


@app.route('/')
def index():
    if 'directory' in session:
        disk_usage = du(session['directory'])
        return render_template(
            'archive.html',
            size=size(disk_usage, system=alternative),
        )
    else:
        return render_template('index.html')


@app.route('/start', methods=['POST'])
def start():
    session_dir = os.urandom(8).hex()
    directory = os.path.join(ARCHIVE_DIR, session_dir)
    os.mkdir(directory)
    session['directory'] = directory

    flash('Session started.', 'success')
    return redirect('/')


@app.route('/archive', methods=['POST'])
def archive():
    if 'directory' not in session:
        flash('Start a session first.', 'error')
        return redirect('/')
    if 'url' not in request.form:
        flash('Provide a URL.', 'error')
        return redirect('/')

    url = request.form['url']
    directory = session['directory']

    remaining = MAX_DOWNLOAD_BYTES - downloaded_bytes()
    if remaining <= 0:
        flash('Archive is full.', 'error')
        return redirect('/')

    # prlimit: no file wget (or anything it runs) writes can grow past what is left of the budget.
    # wget still gets exactly ['wget', url]. While it runs, the total is watched and its whole process
    # group killed past the budget (several files in one run).
    proc = subprocess.Popen(
        ['prlimit', f'--fsize={remaining}', '--', 'wget', url],
        cwd=directory,
        start_new_session=True,
    )
    while proc.poll() is None:
        if downloaded_bytes() > MAX_DOWNLOAD_BYTES:
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            proc.wait()
            break
        time.sleep(0.25)

    if proc.returncode == 0:
        flash(f"Successfully archived {url}.", 'success')
    else:
        flash(f"Failed to archive {url}.", 'error')

    return redirect('/')


@app.route('/close')
def close_session():
    session.pop('directory', None)
    flash('Session ended.', 'success')
    return redirect('/')


if __name__ == '__main__':
    app.run(debug=False, host='0.0.0.0', port=5000)
