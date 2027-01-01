using System;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Windows.Forms;
using AOGConfigOMatic.AgOpenGPS;
using AOGConfigOMatic.Teensy;
using NUnit.Framework;

namespace AOGConfigOMatic.Tests
{
    [TestFixture]
    public class PagesTests
    {
        private string folder = "";

        [SetUp]
        public void Before()
        {
            folder = Path.Combine(TestContext.CurrentContext.WorkDirectory, "t-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(folder);
        }

        [TearDown]
        public void After() => Directory.Delete(folder, true);

        private string Write(string name, string text)
        {
            string path = Path.Combine(folder, name);
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            File.WriteAllText(path, text);
            return path;
        }

        private string Zip(params (string Name, string Text)[] files)
        {
            string path = Path.Combine(folder, "download.zip");
            using (ZipArchive zip = ZipFile.Open(path, ZipArchiveMode.Create))
                foreach (var file in files)
                    using (var writer = new StreamWriter(zip.CreateEntry(file.Name).Open())) writer.Write(file.Text);
            return path;
        }

        // ---- firmware files ----

        [Test]
        public void EveryFirmwareOfTheProgram_IsWhole()
        {
            string[] files = Directory.GetFiles(Path.Combine(TestContext.CurrentContext.TestDirectory, "Firmwares"), "*.hex", SearchOption.AllDirectories);
            Assert.That(files, Has.Length.GreaterThan(20));
            Assert.That(files.Select(f => (f, HexFile.Problem(f))).Where(p => p.Item2 != null), Is.Empty);
        }

        [TestCase(":10000000464346420000015600000000030303007F\n:00000001FF\n", null)]
        [TestCase(":10000000464346420000015600000000030303007F\n", "its end is missing")]
        [TestCase(":100000004643464200000156000000000303030080\n:00000001FF\n", "line 1 is damaged")]
        [TestCase(":1000000046434642000001560000\n", "line 1 is damaged")]
        [TestCase("<!DOCTYPE html>\n", "line 1 is damaged")]
        [TestCase(":00000001FF\n", "there is no program in it")]
        [TestCase("", "this is no firmware file")]
        public void ADamagedFirmwareFile_IsNotWritten(string text, string? problem) =>
            Assert.That(HexFile.Problem(Write("x.hex", text)), Is.EqualTo(problem));

        // ---- installing AgOpenGPS ----

        [TestCase("")]
        [TestCase("AgOpenGPS/")]
        public void ThePrograminTheZip_IsInTheFolder(string root)
        {
            string install = Path.Combine(folder, "AOG");
            Write(@"AOG\AgOpenGPS.exe", "old");
            Write(@"AOG\mine.txt", "mine");
            AgOpenGpsInstall.Install(Zip((root + "AgOpenGPS.exe", "new"), (root + "Firmwares/a.hex", "a")), install);
            Assert.That(File.ReadAllText(Path.Combine(install, "AgOpenGPS.exe")), Is.EqualTo("new"));
            Assert.That(File.ReadAllText(Path.Combine(install, @"Firmwares\a.hex")), Is.EqualTo("a"));
            Assert.That(File.Exists(Path.Combine(install, "mine.txt")), Is.True);
            Assert.That(Directory.GetDirectories(install), Has.Length.EqualTo(1), "nothing of the unpacking is left");
        }

        [Test]
        public void WhileAgOpenGpsRuns_NothingIsChanged()
        {
            string install = Path.Combine(folder, "AOG");
            string lib = Write(@"AOG\A.dll", "old");
            string running = Write(@"AOG\AgOpenGPS.exe", "old");
            string zip = Zip(("A.dll", "new"), ("AgOpenGPS.exe", "new"));
            using (File.Open(running, FileMode.Open, FileAccess.Read, FileShare.Read))
                Assert.That(() => AgOpenGpsInstall.Install(zip, install), Throws.InstanceOf<IOException>().With.Message.Contains("in use"));
            Assert.That(File.ReadAllText(lib), Is.EqualTo("old"));
        }

        [Test]
        public void AZipThatWritesOutsideTheFolder_OrHoldsNoAgOpenGps_IsRefused()
        {
            string install = Path.Combine(folder, "AOG");
            Assert.That(() => AgOpenGpsInstall.Install(Zip(("AgOpenGPS.exe", "x"), ("../outside.txt", "x")), install), Throws.InstanceOf<InvalidDataException>());
            File.Delete(Path.Combine(folder, "download.zip"));
            Assert.That(() => AgOpenGpsInstall.Install(Zip(("Readme.txt", "x")), install), Throws.InstanceOf<InvalidDataException>());
            Assert.That(Directory.GetFiles(folder, "*.txt", SearchOption.AllDirectories), Is.Empty);
        }

        [Test]
        public void TheProgramOfTheFolderItself_IsFoundBeforeACopyUnderIt()
        {
            Write(@"AOG\A backup\AgOpenGPS.exe", "x");
            string own = Write(@"AOG\AgOpenGPS.exe", "x");
            Assert.That(AgOpenGpsInstall.FindExe(Path.Combine(folder, "AOG")), Is.EqualTo(own));
            File.Delete(own);
            Assert.That(AgOpenGpsInstall.FindExe(Path.Combine(folder, "AOG")), Does.EndWith(@"A backup\AgOpenGPS.exe"));
            Assert.That(AgOpenGpsInstall.FindExe(Path.Combine(folder, "nowhere")), Is.Null);
        }

        // ---- the window ----

        [Test, Apartment(System.Threading.ApartmentState.STA)]
        public void EveryPageOpens()
        {
            using (var form = new frmMain())
            {
                form.ShowInTaskbar = false;
                form.Opacity = 0;
                form.Show();
                TabControl pages = form.Controls.OfType<TabControl>().Single();
                // the AgOpenGPS page is left shut: it would ask GitHub for its list
                foreach (TabPage page in pages.TabPages.Cast<TabPage>().Where(p => p.Text != "AgOpenGPS"))
                {
                    pages.SelectedTab = page;
                    form.Refresh();
                    Application.DoEvents();
                }
                form.Close();
                Assert.That(form.IsDisposed, Is.True);
            }
        }
    }
}
