Add-Type -AssemblyName System.Drawing
$W=128; $H=160
$bmp = New-Object System.Drawing.Bitmap($W,$H,[System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.Clear([System.Drawing.Color]::Black)
# 左 6 列红，右 6 列蓝
$g.FillRectangle([System.Drawing.Brushes]::Red, 0,0,6,$H)
$g.FillRectangle([System.Drawing.Brushes]::Blue, $W-6,0,6,$H)
# 上 6 行绿，下 6 行黄
$g.FillRectangle([System.Drawing.Brushes]::Lime, 0,0,$W,6)
$g.FillRectangle([System.Drawing.Brushes]::Yellow, 0,$H-6,$W,6)
# 中线
$g.FillRectangle([System.Drawing.Brushes]::Magenta, 64,0,1,$H)
$g.FillRectangle([System.Drawing.Brushes]::Cyan, 0,80,$W,1)
# 四角白块
$g.FillRectangle([System.Drawing.Brushes]::White, 0,0,4,4)
$g.FillRectangle([System.Drawing.Brushes]::White, $W-4,0,4,4)
$g.FillRectangle([System.Drawing.Brushes]::White, 0,$H-4,4,4)
$g.FillRectangle([System.Drawing.Brushes]::White, $W-4,$H-4,4,4)
$g.Dispose()
$bmp.Save('C:\Users\jt\Desktop\stm\f103\tools\edge_test.png',[System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
'edge_test.png saved'
