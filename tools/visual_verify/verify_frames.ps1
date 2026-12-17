param(
    [Parameter(Mandatory = $true)][string]$SpecPath,
    [Parameter(Mandatory = $true)][string]$InputDir,
    [Parameter(Mandatory = $true)][string]$OutDir,
    [string]$BaselineDir = ""
)

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing

if (-not (Test-Path $SpecPath)) {
    [Console]::WriteLine("Q02 FAIL: spec not found: $SpecPath")
    exit 1
}

$spec = Get-Content $SpecPath -Raw -Encoding UTF8 | ConvertFrom-Json
New-Item -ItemType Directory -Path $OutDir -Force | Out-Null

# Fast locked-bits bitmap helper via C# inline class for sub-second pixel analysis and diff-crop export.
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @"
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

public static class WaterVisualAnalyzer {
    public struct RegionStats {
        public double NonBgRatio;
        public double TargetColorRatio;
        public double MeanLuma;
        public double LumaStdDev;
        public double BaselineDiffRatio;
    }

    public static byte[] LoadBgra(string path, out int width, out int height) {
        using (var src = new Bitmap(path)) {
            width = src.Width;
            height = src.Height;
            var rect = new Rectangle(0, 0, width, height);
            using (var bmp = new Bitmap(width, height, PixelFormat.Format32bppArgb)) {
                using (var g = Graphics.FromImage(bmp)) {
                    g.DrawImage(src, rect);
                }
                var data = bmp.LockBits(rect, ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
                byte[] buf = new byte[width * height * 4];
                Marshal.Copy(data.Scan0, buf, 0, buf.Length);
                bmp.UnlockBits(data);
                return buf;
            }
        }
    }

    public static RegionStats MeasureRegion(
        byte[] buf, int imgW, int imgH,
        int rx, int ry, int rw, int rh,
        int bgR, int bgG, int bgB, int bgTol,
        bool hasTarget, int tgtR, int tgtG, int tgtB, int tgtTol,
        byte[] baseBuf, int aaTol) {
        int x0 = Math.Max(0, rx);
        int y0 = Math.Max(0, ry);
        int x1 = Math.Min(imgW, rx + rw);
        int y1 = Math.Min(imgH, ry + rh);
        long total = 0, nonBg = 0, tgtHit = 0, diffHit = 0;
        double sumL = 0.0, sumL2 = 0.0;

        for (int y = y0; y < y1; ++y) {
            int row = y * imgW * 4;
            for (int x = x0; x < x1; ++x) {
                int idx = row + x * 4;
                int b = buf[idx + 0], g = buf[idx + 1], r = buf[idx + 2];
                total++;
                double luma = 0.299 * r + 0.587 * g + 0.114 * b;
                sumL += luma;
                sumL2 += luma * luma;

                int db = Math.Abs(r - bgR) + Math.Abs(g - bgG) + Math.Abs(b - bgB);
                if (db > bgTol) nonBg++;

                if (hasTarget) {
                    int dt = Math.Abs(r - tgtR) + Math.Abs(g - tgtG) + Math.Abs(b - tgtB);
                    if (dt <= tgtTol) tgtHit++;
                }

                if (baseBuf != null) {
                    int bb = baseBuf[idx + 0], bg2 = baseBuf[idx + 1], br = baseBuf[idx + 2];
                    int mad = Math.Max(Math.Abs(r - br), Math.Max(Math.Abs(g - bg2), Math.Abs(b - bb)));
                    if (mad > aaTol) diffHit++;
                }
            }
        }

        RegionStats st = new RegionStats();
        if (total > 0) {
            st.NonBgRatio = (double)nonBg / total;
            st.TargetColorRatio = (double)tgtHit / total;
            st.MeanLuma = sumL / total;
            double varL = Math.Max(0.0, (sumL2 / total) - st.MeanLuma * st.MeanLuma);
            st.LumaStdDev = Math.Sqrt(varL);
            st.BaselineDiffRatio = (double)diffHit / total;
        }
        return st;
    }

    public static double MeasureDelta(
        byte[] a, byte[] b, int imgW, int imgH,
        int rx, int ry, int rw, int rh, int channelTol) {
        int x0 = Math.Max(0, rx);
        int y0 = Math.Max(0, ry);
        int x1 = Math.Min(imgW, rx + rw);
        int y1 = Math.Min(imgH, ry + rh);
        long total = 0, changed = 0;
        for (int y = y0; y < y1; ++y) {
            int row = y * imgW * 4;
            for (int x = x0; x < x1; ++x) {
                int idx = row + x * 4;
                int mad = Math.Max(Math.Abs(a[idx + 2] - b[idx + 2]),
                          Math.Max(Math.Abs(a[idx + 1] - b[idx + 1]),
                                   Math.Abs(a[idx + 0] - b[idx + 0])));
                total++;
                if (mad > channelTol) changed++;
            }
        }
        return total > 0 ? (double)changed / total : 0.0;
    }

    public static void SaveDiffCrop(
        string actualPath, string baselinePath, string outPath,
        int rx, int ry, int rw, int rh, int pad) {
        using (var act = new Bitmap(actualPath)) {
            int x0 = Math.Max(0, rx - pad);
            int y0 = Math.Max(0, ry - pad);
            int x1 = Math.Min(act.Width, rx + rw + pad);
            int y1 = Math.Min(act.Height, ry + rh + pad);
            int cw = Math.Max(1, x1 - x0);
            int ch = Math.Max(1, y1 - y0);

            bool hasBase = !string.IsNullOrEmpty(baselinePath) && System.IO.File.Exists(baselinePath);
            int outW = hasBase ? cw * 2 + 8 : cw;
            using (var canvas = new Bitmap(outW, ch, PixelFormat.Format32bppArgb)) {
                using (var g = Graphics.FromImage(canvas)) {
                    g.Clear(Color.FromArgb(255, 24, 24, 32));
                    g.DrawImage(act, new Rectangle(0, 0, cw, ch), new Rectangle(x0, y0, cw, ch), GraphicsUnit.Pixel);
                    using (var pen = new Pen(Color.FromArgb(255, 255, 64, 64), 2f)) {
                        g.DrawRectangle(pen, rx - x0, ry - y0, rw, rh);
                    }
                    if (hasBase) {
                        using (var bas = new Bitmap(baselinePath)) {
                            g.DrawImage(bas, new Rectangle(cw + 8, 0, cw, ch), new Rectangle(x0, y0, cw, ch), GraphicsUnit.Pixel);
                            using (var pen = new Pen(Color.FromArgb(255, 64, 224, 160), 2f)) {
                                g.DrawRectangle(pen, cw + 8 + (rx - x0), ry - y0, rw, rh);
                            }
                        }
                    }
                }
                canvas.Save(outPath, ImageFormat.Png);
            }
        }
    }
}
"@

$loaded = @{}
$checks = New-Object System.Collections.Generic.List[object]
$failures = New-Object System.Collections.Generic.List[object]

foreach ($frame in $spec.frames) {
    $imgPath = Join-Path $InputDir $frame.file
    if (-not (Test-Path $imgPath)) {
        $failures.Add([pscustomobject]@{
            frame = $frame.name; region = "_file"; reason = "missing_image"; detail = $imgPath; crop = ""
        })
        continue
    }

    $w = 0; $h = 0
    $buf = [WaterVisualAnalyzer]::LoadBgra($imgPath, [ref]$w, [ref]$h)
    $loaded[$frame.name] = @{ Path = $imgPath; Width = $w; Height = $h; Buf = $buf }

    if ($w -ne [int]$spec.expected_width -or $h -ne [int]$spec.expected_height) {
        $failures.Add([pscustomobject]@{
            frame = $frame.name; region = "_size"; reason = "resolution_mismatch"
            detail = "expected=$($spec.expected_width)x$($spec.expected_height) actual=${w}x${h}"; crop = ""
        })
        continue
    }

    $basePath = ""
    $baseBuf = $null
    if (-not [string]::IsNullOrWhiteSpace($BaselineDir)) {
        $cand = Join-Path $BaselineDir $frame.file
        if (Test-Path $cand) {
            $bw = 0; $bh = 0
            $bb = [WaterVisualAnalyzer]::LoadBgra($cand, [ref]$bw, [ref]$bh)
            if ($bw -eq $w -and $bh -eq $h) {
                $basePath = $cand
                $baseBuf = $bb
            }
        }
    }

    foreach ($reg in $frame.regions) {
        $bgR = if ($null -ne $reg.bg_rgb) { [int]$reg.bg_rgb[0] } else { 10 }
        $bgG = if ($null -ne $reg.bg_rgb) { [int]$reg.bg_rgb[1] } else { 12 }
        $bgB = if ($null -ne $reg.bg_rgb) { [int]$reg.bg_rgb[2] } else { 22 }
        $bgTol = if ($null -ne $reg.bg_tolerance) { [int]$reg.bg_tolerance } else { 45 }

        $hasTgt = ($null -ne $reg.target_rgb)
        $tR = if ($hasTgt) { [int]$reg.target_rgb[0] } else { 0 }
        $tG = if ($hasTgt) { [int]$reg.target_rgb[1] } else { 0 }
        $tB = if ($hasTgt) { [int]$reg.target_rgb[2] } else { 0 }
        $tTol = if ($null -ne $reg.color_tolerance) { [int]$reg.color_tolerance } else { 110 }
        $aaTol = if ($null -ne $reg.aa_tolerance) { [int]$reg.aa_tolerance } else { 18 }

        $st = [WaterVisualAnalyzer]::MeasureRegion(
            $buf, $w, $h,
            [int]$reg.x, [int]$reg.y, [int]$reg.w, [int]$reg.h,
            $bgR, $bgG, $bgB, $bgTol,
            $hasTgt, $tR, $tG, $tB, $tTol,
            $baseBuf, $aaTol
        )

        $regOk = $true
        $reason = ""
        if ($null -ne $reg.min_non_bg_ratio -and $st.NonBgRatio -lt [double]$reg.min_non_bg_ratio) {
            $regOk = $false
            $reason = "non_bg_ratio=$([Math]::Round($st.NonBgRatio,4)) < min=$([double]$reg.min_non_bg_ratio)"
        }
        if ($regOk -and $null -ne $reg.min_luma_stddev -and $st.LumaStdDev -lt [double]$reg.min_luma_stddev) {
            $regOk = $false
            $reason = "luma_stddev=$([Math]::Round($st.LumaStdDev,2)) < min=$([double]$reg.min_luma_stddev)"
        }
        if ($regOk -and $hasTgt -and $null -ne $reg.min_target_color_ratio -and $st.TargetColorRatio -lt [double]$reg.min_target_color_ratio) {
            $regOk = $false
            $reason = "target_color_ratio=$([Math]::Round($st.TargetColorRatio,4)) < min=$([double]$reg.min_target_color_ratio)"
        }
        if ($regOk -and $null -ne $baseBuf -and $null -ne $reg.max_baseline_diff_ratio -and $st.BaselineDiffRatio -gt [double]$reg.max_baseline_diff_ratio) {
            $regOk = $false
            $reason = "baseline_diff_ratio=$([Math]::Round($st.BaselineDiffRatio,4)) > max=$([double]$reg.max_baseline_diff_ratio)"
        }

        $cropPath = ""
        if (-not $regOk) {
            $cropPath = Join-Path $OutDir ("diff_" + $frame.name + "_" + $reg.name + ".png")
            [WaterVisualAnalyzer]::SaveDiffCrop(
                $imgPath, $basePath, $cropPath,
                [int]$reg.x, [int]$reg.y, [int]$reg.w, [int]$reg.h, 24
            )
            $failures.Add([pscustomobject]@{
                frame = $frame.name; region = $reg.name; reason = $reason; detail = $imgPath; crop = $cropPath
            })
        }

        $checks.Add([pscustomobject]@{
            frame = $frame.name
            region = $reg.name
            ok = $regOk
            non_bg_ratio = [Math]::Round($st.NonBgRatio, 4)
            target_color_ratio = [Math]::Round($st.TargetColorRatio, 4)
            luma_stddev = [Math]::Round($st.LumaStdDev, 2)
            baseline_diff_ratio = [Math]::Round($st.BaselineDiffRatio, 4)
            reason = $reason
            crop = $cropPath
        })
    }
}

if ($null -ne $spec.state_deltas) {
    foreach ($d in $spec.state_deltas) {
        if (-not $loaded.ContainsKey($d.from_frame) -or -not $loaded.ContainsKey($d.to_frame)) {
            $failures.Add([pscustomobject]@{
                frame = "$($d.from_frame)->$($d.to_frame)"; region = $d.name
                reason = "missing_delta_frame"; detail = ""; crop = ""
            })
            continue
        }
        $fa = $loaded[$d.from_frame]
        $fb = $loaded[$d.to_frame]
        $tol = if ($null -ne $d.channel_tolerance) { [int]$d.channel_tolerance } else { 20 }
        $delta = [WaterVisualAnalyzer]::MeasureDelta(
            $fa.Buf, $fb.Buf, $fa.Width, $fa.Height,
            [int]$d.x, [int]$d.y, [int]$d.w, [int]$d.h, $tol
        )
        $ok = ($delta -ge [double]$d.min_changed_ratio)
        $cropPath = ""
        $reason = ""
        if (-not $ok) {
            $reason = "changed_ratio=$([Math]::Round($delta,4)) < min=$([double]$d.min_changed_ratio)"
            $cropPath = Join-Path $OutDir ("diff_delta_" + $d.name + ".png")
            [WaterVisualAnalyzer]::SaveDiffCrop(
                $fb.Path, $fa.Path, $cropPath,
                [int]$d.x, [int]$d.y, [int]$d.w, [int]$d.h, 24
            )
            $failures.Add([pscustomobject]@{
                frame = "$($d.from_frame)->$($d.to_frame)"; region = $d.name
                reason = $reason; detail = $fb.Path; crop = $cropPath
            })
        }
        $checks.Add([pscustomobject]@{
            frame = "$($d.from_frame)->$($d.to_frame)"
            region = $d.name
            ok = $ok
            changed_ratio = [Math]::Round($delta, 4)
            reason = $reason
            crop = $cropPath
        })
    }
}

$report = [pscustomobject]@{
    spec = $SpecPath
    input_dir = $InputDir
    passed = ($failures.Count -eq 0)
    total_checks = $checks.Count
    failed_count = $failures.Count
    first_failure = if ($failures.Count -gt 0) { $failures[0] } else { $null }
    checks = $checks
}
$reportPath = Join-Path $OutDir "q02_report.json"
$report | ConvertTo-Json -Depth 6 | Set-Content -Path $reportPath -Encoding UTF8

if ($failures.Count -gt 0) {
    $f = $failures[0]
    [Console]::WriteLine("Q02 FAIL: failed=$($failures.Count)/$($checks.Count) first=$($f.frame).$($f.region) reason=$($f.reason) crop=$($f.crop) report=$reportPath")
    exit 1
}

[Console]::WriteLine("Q02 PASS: checks=$($checks.Count)/$($checks.Count) report=$reportPath")
exit 0
