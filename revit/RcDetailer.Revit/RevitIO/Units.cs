using Autodesk.Revit.DB;

namespace RcDetailer.Revit.RevitIO
{
    /// <summary>Engine works in mm; Revit internal units are feet.</summary>
    internal static class Units
    {
        public static double ToMm(double feet) => UnitUtils.ConvertFromInternalUnits(feet, UnitTypeId.Millimeters);

        public static double ToFeet(double mm) => UnitUtils.ConvertToInternalUnits(mm, UnitTypeId.Millimeters);

        public static double[] ToMm(XYZ p) => new[] { ToMm(p.X), ToMm(p.Y), ToMm(p.Z) };

        public static XYZ ToXyz(double[] mm) => new XYZ(ToFeet(mm[0]), ToFeet(mm[1]), ToFeet(mm[2]));
    }
}
