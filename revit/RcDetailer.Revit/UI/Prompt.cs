using System.Linq;
using System.Windows.Forms;

namespace RcDetailer.Revit.UI
{
    /// <summary>A small modal form of labelled text fields. Returns the values, or null if cancelled.</summary>
    internal static class Prompt
    {
        public static string[]? Show(string title, params (string Label, string Initial)[] fields)
        {
            using var form = new Form
            {
                Text = title,
                FormBorderStyle = FormBorderStyle.FixedDialog,
                MaximizeBox = false,
                MinimizeBox = false,
                StartPosition = FormStartPosition.CenterParent,
                AutoSize = true,
                AutoSizeMode = AutoSizeMode.GrowAndShrink,
            };
            var layout = new TableLayoutPanel { ColumnCount = 2, AutoSize = true, Padding = new Padding(12) };
            var boxes = fields.Select(f =>
            {
                layout.Controls.Add(new Label { Text = f.Label, AutoSize = true, Anchor = AnchorStyles.Left });
                var box = new TextBox { Text = f.Initial, Width = 220 };
                layout.Controls.Add(box);
                return box;
            }).ToList();
            var ok = new Button { Text = "OK", DialogResult = DialogResult.OK };
            var cancel = new Button { Text = "Cancel", DialogResult = DialogResult.Cancel };
            layout.Controls.Add(ok);
            layout.Controls.Add(cancel);
            form.AcceptButton = ok;
            form.CancelButton = cancel;
            form.Controls.Add(layout);
            return form.ShowDialog() == DialogResult.OK ? boxes.Select(b => b.Text.Trim()).ToArray() : null;
        }
    }
}
