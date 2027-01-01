// SPDX-License-Identifier: GPL-2.0-only
using System;
using System.IO;
using System.Windows.Forms;
using System.Diagnostics;
internal static class Program {
    [STAThread] static int Main(string[] args) {
        if(Unattended.Wanted(args))return Unattended.Run(args,AppDomain.CurrentDomain.BaseDirectory);
        Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false);
        try {
            bool test=args.Length==1&&args[0]=="--test-profile";
            if(args.Length>0&&!test)throw new ArgumentException("Supported optional arguments: --test-profile, or --play / --prepare with --iso=DISC");
            var session=new Session(Session.FindRoot(AppDomain.CurrentDomain.BaseDirectory),test);
            // The art is made from the player's disc: at the first start, and again when HD textures can improve it.
            string folder=ArtBuilder.Folder(),hd=LaunchCore.TextureReplaceFolder(session.Root);
            if(!ArtBuilder.Ready(folder,hd,true))using(var first=new FirstWindow(session,folder,hd))if(first.ShowDialog()!=DialogResult.OK&&!ArtBuilder.Ready(folder,hd,false))return 0;
            using(var w=new Telly(session){Newcomer=!File.Exists(session.Config)})Application.Run(w);
            return 0;
        }catch(Exception e){
            string hint=e is FileNotFoundException?"":"\n\nIf this keeps happening, delete the launcher-art folder and start the launcher again.";
            MessageBox.Show(e.Message+hint,About.Name+"   |   Unofficial fan project",MessageBoxButtons.OK,MessageBoxIcon.Warning);
            return 1;
        }
    }
}
