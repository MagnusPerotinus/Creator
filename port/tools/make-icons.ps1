# Rebuild the Windows icons from vector outlines based on the C-LAB wordmark
# on the Creator SL / Notator SL manual cover. No scan or installed font needed.
param([string] $Destination = (Join-Path $PSScriptRoot '..\resources'))
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$assemblies = @('System.Drawing')
if ($PSVersionTable.PSEdition -eq 'Core') {
    $assemblies += 'System.Drawing.Common', 'System.Drawing.Primitives'
    $assemblies += @(Get-ChildItem "$PSHOME\System.Private.Windows.*.dll" | Select-Object -ExpandProperty FullName)
}
Add-Type -ReferencedAssemblies $assemblies -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;

public static class CreatorIcons
{
    static GraphicsPath Tile(float inset, float radius)
    {
        float a = inset, b = 256 - inset - 2*radius, d = radius * 2;
        var path = new GraphicsPath();
        path.AddArc(a, a, d, d, 180, 90);
        path.AddArc(b, a, d, d, 270, 90);
        path.AddArc(b, b, d, d, 0, 90);
        path.AddArc(a, b, d, d, 90, 90);
        path.CloseFigure();
        return path;
    }

    // The thin dash enters the C. The A has an open, angled counter and
    // shares its baseline with the L and the two bowls of the B.
    static GraphicsPath Wordmark(bool small)
    {
        var path = new GraphicsPath(FillMode.Alternate);
        path.AddBezier(178,10, 102,-20, 0,20, 0,125);
        path.AddBezier(0,125, 0,229, 89,269, 178,240);
        path.AddLine(178,240,178,163);
        path.AddBezier(178,163, 138,184, 91,171, 91,125);
        path.AddBezier(91,125, 91,79, 135,67, 178,88);
        path.CloseFigure();
        int weight = small ? 25 : 11;
        path.AddRectangle(new Rectangle(140,120-weight/2,140,weight));
        if (small) return path;
        path.StartFigure();
        path.AddLines(new Point[]{ new Point(295,7),new Point(376,7),new Point(376,172),
            new Point(434,172),new Point(492,7),new Point(588,7),new Point(643,172),
            new Point(643,7),new Point(778,7) });
        path.AddBezier(778,7,850,7,857,95,804,115);
        path.AddBezier(804,115,871,125,864,244,774,244);
        path.AddLines(new Point[]{ new Point(774,244),new Point(511,244),new Point(531,167),
            new Point(552,167),new Point(540,103),new Point(499,244),new Point(295,244) });
        path.CloseFigure();
        path.StartFigure();
        path.AddLine(724,63,740,63);
        path.AddBezier(740,63,760,63,760,94,740,94);
        path.AddLine(740,94,724,94);
        path.CloseFigure();
        path.StartFigure();
        path.AddLine(724,149,744,149);
        path.AddBezier(744,149,771,149,771,186,744,186);
        path.AddLine(744,186,724,186);
        path.CloseFigure();
        return path;
    }

    static Bitmap Draw(int size)
    {
        const int oversample = 4;
        int dim = size * oversample;
        bool small = size < 32;
        using (var buffer = new Bitmap(dim, dim, PixelFormat.Format32bppPArgb)) {
            using (var g = Graphics.FromImage(buffer))
            using (var rim = Tile(5,48))
            using (var face = Tile(9,44))
            using (var edge = new LinearGradientBrush(new Point(128,5),new Point(128,251),
                Color.FromArgb(153,164,177),Color.FromArgb(49,54,64)))
            using (var ground = new LinearGradientBrush(new Point(128,9),new Point(128,247),
                Color.FromArgb(53,57,65),Color.FromArgb(15,18,24)))
            using (var cyan = new SolidBrush(Color.FromArgb(137,224,255)))
            using (var pink = new SolidBrush(Color.FromArgb(255,154,230)))
            using (var logo = Wordmark(small)) {
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.ScaleTransform(dim/256f,dim/256f);
                g.FillPath(edge,rim);
                g.FillPath(ground,face);
                var state = g.Save();
                if (small) {
                    g.TranslateTransform(44,53);
                    g.ScaleTransform(0.65f,0.60f);
                } else {
                    g.TranslateTransform(20,88);
                    g.ScaleTransform(216f/850,0.288f);
                }
                g.FillPath(cyan,logo);
                g.Restore(state);
                if (!small) {
                    g.FillRectangle(pink,35,194,71,5);
                    g.FillRectangle(cyan,110,194,111,5);
                }
            }
            var result = new Bitmap(size,size,PixelFormat.Format32bppArgb);
            using (var g = Graphics.FromImage(result)) {
                g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                g.PixelOffsetMode = PixelOffsetMode.Half;
                g.DrawImage(buffer,new Rectangle(0,0,size,size),0,0,dim,dim,GraphicsUnit.Pixel);
            }
            return result;
        }
    }

    static byte[] Frame(int size)
    {
        using (var image = Draw(size))
        using (var data = new MemoryStream())
        using (var w = new BinaryWriter(data)) {
            if (size >= 128) {
                image.Save(data,ImageFormat.Png);
            } else {
                // 32-bit Windows DIB with a bottom-up alpha channel and AND mask.
                int stride = ((size+31)/32)*4;
                w.Write(40); w.Write(size); w.Write(size*2);
                w.Write((short)1); w.Write((short)32);
                w.Write(0); w.Write(size*size*4); w.Write(new byte[16]);
                byte[] mask = new byte[size*stride];
                for (int row=0; row<size; ++row) {
                    for (int x=0; x<size; ++x) {
                        var color = image.GetPixel(x,size-1-row);
                        w.Write(color.ToArgb());
                        if (color.A == 0) mask[row*stride+x/8] |= (byte)(128 >> (x%8));
                    }
                }
                w.Write(mask);
            }
            return data.ToArray();
        }
    }

    public static void Write(string path)
    {
        int[] sizes = {16,20,24,32,40,48,64,96,128,256};
        byte[][] frames = new byte[sizes.Length][];
        using (var w = new BinaryWriter(File.Create(path))) {
            w.Write((short)0); w.Write((short)1); w.Write((short)sizes.Length);
            int offset = 6+16*sizes.Length;
            for (int i=0; i<sizes.Length; ++i) {
                int n=sizes[i];
                frames[i] = Frame(n);
                w.Write((byte)n); w.Write((byte)n); w.Write((short)0);
                w.Write((short)1); w.Write((short)32);
                w.Write(frames[i].Length); w.Write(offset);
                offset += frames[i].Length;
            }
            foreach (var frame in frames) w.Write(frame);
        }
    }
}
'@
$dir = (New-Item -ItemType Directory -Force -Path $Destination).FullName
[CreatorIcons]::Write((Join-Path $dir 'creator.ico'))
