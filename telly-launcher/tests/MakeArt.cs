// MakeArt.exe ISO OUT HDFOLDER: builds the art once, without a window.
using System;using System.Diagnostics;
static class MakeArt{static int Main(string[] a){try{var t=Stopwatch.StartNew();ArtBuilder.Make(a[0],a[1],a[2],(s,d)=>Console.WriteLine("{0,6:0.00} s {1:0}% {2}",t.Elapsed.TotalSeconds,d*100,s));Console.WriteLine("memory "+(Process.GetCurrentProcess().PeakWorkingSet64>>20)+" MB");return 0;}catch(Exception e){Console.WriteLine(e);return 1;}}}
