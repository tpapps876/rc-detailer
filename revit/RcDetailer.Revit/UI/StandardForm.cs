using System.Collections.Generic;
using System.Globalization;
using System.Text.Json.Nodes;
using System.Windows.Forms;

namespace RcDetailer.Revit.UI
{
    /// <summary>
    /// Edits the company-standard switches stored with the recipe (model "standard"). A box left
    /// in its middle state, or a blank number, keeps the engine's default, so the add-in holds no
    /// copy of the defaults (they live in core DetailingStandard).
    /// </summary>
    internal sealed class StandardForm : Form
    {
        private static readonly (string Key, string Label)[] Switches =
        {
            ("openingDiagonals", "Diagonal bars at opening corners"),
            ("wallOpeningUBars", "U-bars round wall openings"),
            ("wallCornerUBars", "U-bars at wall L corners (instead of L-bars)"),
            ("autoResolveClashes", "Fix common clashes automatically"),
            ("crankClashes", "Crank straight bars locally (instead of moving the whole bar)"),
            ("liftPitCornerUBars", "Lift pits: U-bars at the wall corners"),
        };

        private static readonly (string Key, string Label)[] Numbers =
        {
            ("maxLinkShift", "Largest automatic link nudge (mm)"),
            ("maxCastInShift", "Largest move clear of a cast-in (mm)"),
            ("crankSlope", "Crank slope, run per unit offset (1 in n)"),
            ("kickerHeight", "Proposed pours: kicker height (mm, 0 = none)"),
            ("maxWallLift", "Proposed pours: longest wall lift (mm)"),
            ("liftPitMaxPlan", "Lift pits: largest plan size recognised (mm)"),
            ("liftPitMaxDepth", "Lift pits: tallest walls recognised (mm)"),
        };

        private readonly Dictionary<string, CheckBox> _switches = new();
        private readonly Dictionary<string, TextBox> _numbers = new();

        public StandardForm(JsonObject standard)
        {
            Text = "RC Detailer: standard";
            FormBorderStyle = FormBorderStyle.FixedDialog;
            MaximizeBox = MinimizeBox = false;
            StartPosition = FormStartPosition.CenterScreen;
            AutoSize = true;
            AutoSizeMode = AutoSizeMode.GrowAndShrink;

            var layout = new TableLayoutPanel { ColumnCount = 2, AutoSize = true, Padding = new Padding(12) };
            foreach (var (key, label) in Switches)
            {
                var box = new CheckBox { Text = label, ThreeState = true, AutoSize = true };
                box.CheckState = standard[key] is JsonValue v && v.TryGetValue(out bool on)
                    ? (on ? CheckState.Checked : CheckState.Unchecked)
                    : CheckState.Indeterminate;
                _switches[key] = box;
                layout.Controls.Add(box);
                layout.SetColumnSpan(box, 2);
            }
            foreach (var (key, label) in Numbers)
            {
                layout.Controls.Add(new Label { Text = label, AutoSize = true, Anchor = AnchorStyles.Left });
                var text = new TextBox { Width = 80 };
                if (standard[key] is JsonValue v && v.TryGetValue(out double d))
                    text.Text = d.ToString(CultureInfo.InvariantCulture);
                _numbers[key] = text;
                layout.Controls.Add(text);
            }
            layout.Controls.Add(new Label
            {
                Text = "Middle state / blank = engine default.", AutoSize = true, ForeColor = System.Drawing.Color.DimGray,
            });
            var buttons = new FlowLayoutPanel { AutoSize = true, FlowDirection = FlowDirection.RightToLeft };
            var cancel = new Button { Text = "Cancel", DialogResult = DialogResult.Cancel };
            var ok = new Button { Text = "OK", DialogResult = DialogResult.OK };
            buttons.Controls.Add(cancel);
            buttons.Controls.Add(ok);
            layout.Controls.Add(buttons);
            AcceptButton = ok;
            CancelButton = cancel;
            Controls.Add(layout);
        }

        /// <summary>Writes the choices into `standard`: removed keys mean the engine default.</summary>
        public List<string> ApplyTo(JsonObject standard)
        {
            var problems = new List<string>();
            foreach (var (key, box) in _switches)
            {
                if (box.CheckState == CheckState.Indeterminate) standard.Remove(key);
                else standard[key] = box.CheckState == CheckState.Checked;
            }
            foreach (var (key, text) in _numbers)
            {
                var s = text.Text.Trim();
                if (s.Length == 0) standard.Remove(key);
                else if (double.TryParse(s, NumberStyles.Float, CultureInfo.InvariantCulture, out var d) && d >= 0)
                    standard[key] = d;
                else problems.Add($"{key}: '{s}' is not a number; left unchanged.");
            }
            return problems;
        }
    }
}
