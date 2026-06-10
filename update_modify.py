import os
import re
import shutil

# --- 設定 ---
# PlatformIOプロジェクトのルートディレクトリ
PIO_PJ_ROOT = 'C:\\Users\\0020828.pecjjp\\Documents\\PlatformIO\\Projects\\3次試作\\obata try 2ch switch Timer PWM v2'
# PIO_PJ_ROOT = 'C:\\Users\\yoroy\\temp'
# CubeMXのコード生成ディレクトリ（.iocファイルがある場所）
CUBEMX_ROOT = 'C:\\Users\\yoroy\\STM32CubeIDE\\workspace_1.18.1\\fuse'

# コピー元とコピー先のディレクトリ
SOURCE_DIRS = [
    os.path.join(CUBEMX_ROOT, 'Core', 'Inc'),
    os.path.join(CUBEMX_ROOT, 'Core', 'Src'),
    os.path.join(CUBEMX_ROOT, 'Core', 'Startup')
]
DEST_DIR = os.path.join(PIO_PJ_ROOT, 'src', 'cubemx')

# 置き換えルール (正規表現パターン)
REPLACEMENT_RULES = {
    # re.compile(r'hiwdg\.Init\.Reload\s*=\s*\d+;'): 'hiwdg.Init.Reload = IWDG_RELOAD_USER;',
    re.compile(r'htim14\.Init\.Period\s*=\s*\d+;') : 'htim14.Init.Period = TIM4_PERIOD_USER;',
    re.compile(r'htim16\.Init\.Period\s*=\s*\d+;') : 'htim16.Init.Period = TIM16_PWM_PERIOD_USER;',
    re.compile(r'htim17\.Init\.Period\s*=\s*\d+;') : 'htim17.Init.Period = TIM17_PWM_PERIOD_USER;',
    re.compile(r'htim3\.Init\.Prescaler\s*=\s*\d+;'): 'htim3.Init.Prescaler = TIM3_PRESCALER_USER;',
    re.compile(r'htim3\.Init\.Period\s*=\s*\d+;'): 'htim3.Init.Period = TIM3_PERIOD_USER;',
    re.compile(r'huart1\.Init\.BaudRate\s*=\s*\d+;') : 'huart1.Init.BaudRate = UART1_BAUDRATE_USER;',
    
}

# コピー先のディレクトリはあらかじめ用意しておくこと(安全のため)
def copy_files():
    for source_dir in SOURCE_DIRS:
        for filename in os.listdir(source_dir):
            src = os.path.join(source_dir, filename)
            dst = os.path.join(DEST_DIR, filename)
            print(f"{src}\n{dst}")
            try:
                shutil.copyfile(src, dst)
            except Exception as e:
                print(f"エラー: {filename} のコピーに失敗しました - {e}")
                       
    src = os.path.join(CUBEMX_ROOT, "fuse.ioc")
    dst = os.path.join(PIO_PJ_ROOT, "fuse.ioc")
    print(f"{src}\n{dst}")
    try:
        shutil.copyfile(src, dst)
    except Exception as e:
        print(f"エラー: {filename} のコピーに失敗しました - {e}")
    
    print("\nコピーが完了しました。")

def modify_main_c():
    src = os.path.join(DEST_DIR, 'main.c')
    print(src)
    with open(src, 'r', encoding='utf-8') as f:
        content = f.read()
        # 置き換えを実行
        for pattern, replacement in REPLACEMENT_RULES.items():
            content = pattern.sub(replacement, content)
   # 変更をファイルに書き戻す
    with open(src, 'w') as f:
        f.write(content)

    print(f"ファイルの内容を修正しました。")

if __name__ == '__main__':
    copy_files()
    modify_main_c()
