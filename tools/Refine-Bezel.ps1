param(
    [Parameter(Mandatory)][string]$SourcePng,
    [Parameter(Mandatory)][string]$OutputPng,
    [Parameter(Mandatory)][string]$OutputBmp
)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing.Common,System.Drawing.Primitives,System.Private.Windows.GdiPlus,System.Private.Windows.Core,System.Console -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
public static class BezelRefinement {
 static bool Key(Color c)=>c.R==255&&c.G==0&&c.B==255;
 public static void Run(string input,string png,string bmp) {
  using var source=new Bitmap(input);int w=source.Width,h=source.Height;
  if(w!=1440||h!=1080)throw new Exception("Unexpected source dimensions");
  using var result=new Bitmap(w,h);int shadows=0,highlights=0,opened=0,maxShift=0;
  int[] boundary=new int[w];Array.Fill(boundary,-1);
  for(int x=260;x<1180;x++)for(int y=600;y<750;y++)if(Key(source.GetPixel(x,y)))boundary[x]=y+1;
  // Three HD pixels = 2.13 cabinet pixels. Move the adjacent bevel too,
  // tapering to zero at the sides and before the lower openings.
  for(int y=0;y<h;y++)for(int x=0;x<w;x++) {
   var old=source.GetPixel(x,y);var c=old;
   if(boundary[x]>=0 && y>=boundary[x] && y<boundary[x]+20) {
    double delta=1.5*(1+Math.Cos(Math.PI*(x-720)/460.0));
    double local=(y-boundary[x])/20.0;
    int sy=(int)Math.Floor(y-delta*(1-local)+0.5);
    maxShift=Math.Max(maxShift,y-sy);c=source.GetPixel(x,sy);
   }
   if(Key(c)) {result.SetPixel(x,y,Color.FromArgb(255,0,255));if(!Key(old))opened++;continue;}
   int peak=Math.Max(c.R,Math.Max(c.G,c.B));
   double t=Math.Clamp((peak-48)/80.0,0,1);
   double scale=1-0.25*t*t*(3-2*t);
   var toned=Color.FromArgb((int)Math.Round(c.R*scale),(int)Math.Round(c.G*scale),(int)Math.Round(c.B*scale));
   if(peak<=48) {if(c.R!=toned.R||c.G!=toned.G||c.B!=toned.B)throw new Exception("Shadow changed");shadows++;}
   if(peak>=128) {if(Math.Abs(Math.Max(toned.R,Math.Max(toned.G,toned.B))-peak*0.75)>0.501)throw new Exception("Highlight curve mismatch");highlights++;}
   result.SetPixel(x,y,toned);
  }
  int keyChanges=0;
  for(int y=0;y<h;y++)for(int x=0;x<w;x++) {
   bool was=Key(source.GetPixel(x,y)),now=Key(result.GetPixel(x,y));
   if(was&&!now)throw new Exception("Opening contracted");
   if(was!=now){keyChanges++;if(x<260||x>=1180||y<720||y>=750)throw new Exception("Opening change outside requested region");}
  }
  result.Save(png,ImageFormat.Png);result.Save(bmp,ImageFormat.Bmp);
  Console.WriteLine($"1440x1080; maximum shift={maxShift} source pixels; new opening pixels={opened}; mask changes={keyChanges}; unchanged dark pixels={shadows}; highlights at 75%={highlights}");
 }
}
'@
[BezelRefinement]::Run($SourcePng,$OutputPng,$OutputBmp)
